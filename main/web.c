#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "web.h"
#include "runtime.h"
#include "web_state.h"
#include "esp_netif.h"
#include "lwip/sockets.h"

esp_err_t agent_web_ask(httpd_req_t *req);

extern const char page_start[] asm("_binary_index_html_start");
static esp_err_t index_page(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_sendstr(req, page_start);
}

static bool number(const char *query,const char *key,unsigned base,uint64_t limit,uint64_t *out)
{
    char value[24];
    if (httpd_query_key_value(query,key,value,sizeof(value))!=ESP_OK || !value[0]) return false;
    if (base==16 && strlen(value)!=16) return false;
    for (const char *p=value;*p;p++) {
        if (base==16 ? !isxdigit((unsigned char)*p) : !isdigit((unsigned char)*p)) return false;
    }
    errno=0;
    unsigned long long n=strtoull(value,NULL,base);
    if (errno==ERANGE || n>limit) return false;
    *out=n;
    return true;
}

static esp_err_t course_action(httpd_req_t *req)
{
    char query[112], header[5];
    uint64_t boot,slot,generation,run;
    /* Same-origin UI sends a custom header. Cross-origin forms cannot send it. */
    if (httpd_req_get_hdr_value_str(req,"X-MOBan-UI",header,sizeof(header))!=ESP_OK ||
        strcmp(header,"1")!=0) return httpd_resp_send_err(req,HTTPD_403_FORBIDDEN,"UI header required");
    if (httpd_req_get_url_query_str(req,query,sizeof(query))!=ESP_OK ||
        !number(query,"boot",16,UINT64_MAX,&boot) || !number(query,"slot",10,MO_SLOT_COUNT-1,&slot) ||
        !number(query,"gen",10,UINT32_MAX,&generation) || !number(query,"run",10,UINT32_MAX,&run))
        return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid target");
    uint64_t action = (uintptr_t)req->user_ctx;
    if (!action && (!number(query,"action",10,MO_STOP_COURSE,&action) || action < MO_START_TEMP))
        return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Unknown action");
    int rc=device_course_action((enum mo_action)action,boot,(unsigned)slot,(uint32_t)generation,(uint32_t)run);
    httpd_resp_set_type(req,"application/json");
    if (rc==MO_OK) return httpd_resp_sendstr(req,"{\"ok\":true}");
    char body[36];
    snprintf(body,sizeof(body),"{\"error\":%d}",rc);
    httpd_resp_set_status(req,"409 Conflict");
    return httpd_resp_sendstr(req,body);
}

esp_err_t web_register_routes(httpd_handle_t server)
{
    const httpd_uri_t routes[] = {
        {.uri="/", .method=HTTP_GET, .handler=index_page},
        {.uri="/api/state", .method=HTTP_GET, .handler=web_send_state},
        {.uri="/api/ask", .method=HTTP_POST, .handler=agent_web_ask},
        {.uri="/api/start", .method=HTTP_POST, .handler=course_action, .user_ctx=(void*)MO_START_TEMP},
        {.uri="/api/resume", .method=HTTP_POST, .handler=course_action, .user_ctx=(void*)MO_RESUME_COURSE},
        {.uri="/api/action", .method=HTTP_POST, .handler=course_action}
    };
    for (size_t i=0; i<sizeof(routes)/sizeof(routes[0]); ++i) {
        esp_err_t err=httpd_register_uri_handler(server,&routes[i]);
        if (err!=ESP_OK) return err;
    }
    return ESP_OK;
}

esp_err_t web_start(void)
{
    httpd_config_t cfg=HTTPD_DEFAULT_CONFIG();
    static struct ifreq ap_interface;
    esp_netif_t *ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (!ap || esp_netif_get_netif_impl_name(ap, ap_interface.ifr_name) != ESP_OK)
        return ESP_ERR_INVALID_STATE;
    cfg.if_name = &ap_interface;
    cfg.stack_size=6144;
    cfg.lru_purge_enable=true;
    httpd_handle_t server;
    esp_err_t e=httpd_start(&server,&cfg);
    if(e!=ESP_OK) return e;
    e=web_register_routes(server);
    if(e!=ESP_OK) httpd_stop(server);
    return e;
}
