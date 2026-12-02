"""Exercise the downloaded Windows app with the installed Edge browser."""
import os
import unittest
from urllib.parse import parse_qs, urlsplit
from test_lab import LabServer


@unittest.skipUnless(os.name == "nt" and os.environ.get("MOBAN_LAB_EXE"), "Windows package required")
class WindowsLabUI(LabServer):
    def test_classroom_and_recovery(self):
        from playwright.sync_api import expect, sync_playwright

        with sync_playwright() as playwright:
            browser = playwright.chromium.launch(channel="msedge")
            page = browser.new_page()
            errors = []
            page.on("pageerror", lambda error: errors.append(str(error)))
            page.goto(self.base)
            rows = page.locator("#slots .row")
            expect(rows.nth(0)).to_contain_text("°C")
            expect(rows.nth(2)).to_contain_text("300 mm")

            page.locator("#action").click()
            expect(page.locator("#samples")).to_contain_text("°C")
            page.locator("#stop").click()
            expect(page.locator("#phase")).to_contain_text("已停止")

            page.locator("#target").select_option("2")
            page.locator("#action").click()
            page.locator("#mm").fill("100")
            page.locator("#set-mm").click()
            expect(page.locator("#timer")).to_contain_text("计时暂停")

            page.locator("#line-mode").select_option("1")
            page.locator("#branch-lines").click()
            expect(rows.nth(2)).to_contain_text("通信故障")
            expect(rows.nth(0)).to_contain_text("°C")
            page.locator("#line-mode").select_option("0")
            page.locator("#branch-lines").click()
            page.locator("#recovery summary").click()
            expect(page.locator("#recovery-slots")).to_contain_text("已恢复")
            self.assertFalse(errors, errors)
            browser.close()

    def test_startup_diagnostics(self):
        from playwright.sync_api import expect, sync_playwright

        with sync_playwright() as playwright:
            browser = playwright.chromium.launch(channel="msedge")
            page = browser.new_page()
            page.goto(self.base)
            bus, mic = page.locator("#diag-bus"), page.locator("#diag-mic")
            reboot = page.locator("#bench-reboot")
            for profile, field, text in (("bus-disabled", bus, "未启用"), ("bus-pins", bus, "0x102"),
                                         ("bus-init", bus, "I²C"), ("mic-read", mic, "0x107")):
                page.locator("#boot-profile").select_option(profile)
                reboot.click()
                expect(field).to_contain_text(text)
            expect(bus).to_contain_text("正在轮询槽位")
            expect(page.locator("#slots .row").first).to_contain_text("°C")
            browser.close()

    def test_open_page_survives_device_restart(self):
        from playwright.sync_api import expect, sync_playwright

        with sync_playwright() as playwright:
            browser = playwright.chromium.launch(channel="msedge")
            page = browser.new_page()
            page.goto(self.base)
            start, stop = page.locator("#action"), page.locator("#stop")
            expect(start).to_be_enabled()
            page.locator("#apply-fault").click()
            expect(page.locator("#bench-status")).to_contain_text("已应用到左手")
            start.click()
            expect(page.locator("#samples")).to_contain_text("°C")
            expect(stop).to_be_enabled()
            old_boot = page.request.get(self.base + "/api/state").json()["boot"]

            # Delay one real, fully received status response from this boot.
            # Restore fetch immediately so normal polling and actions keep running.
            page.evaluate("""async () => {
                const network = window.fetch;
                let release, received;
                const gate = new Promise(resolve => {release = resolve;});
                window.fetch = (...args) => {
                    received = network(...args).then(async response => {
                        await response.clone().text();
                        return response;
                    });
                    return received.then(async response => {await gate; return response;});
                };
                let pending;
                try {pending = refresh();} finally {window.fetch = network;}
                window.deliverOldStatus = () => {release(); return pending;};
                await received;
            }""")

            def restart_before_delivery(route):
                port = urlsplit(self.base).port
                self.shutdown(self.process)
                self.start_lab(port)
                route.continue_()

            page.route("**/api/action?*", restart_before_delivery, times=1)
            with page.expect_response(lambda r: urlsplit(r.url).path == "/api/action") as stopped:
                stop.click()
            rejected = stopped.value
            self.assertEqual(parse_qs(urlsplit(rejected.url).query)["boot"], [old_boot])
            self.assertEqual((rejected.status, rejected.json()), (409, {"error": 2}))
            expect(page.locator("#result")).to_contain_text("设备已重启")
            expect(page.locator("#phase")).to_contain_text("待开始")
            expect(page.locator("#bench-status")).to_be_empty()
            # Inspect in the same turn as delivery. A retrying assertion could
            # hide a rollback when the next periodic poll corrects the screen.
            after_late_reply = page.evaluate("""async () => {
                await window.deliverOldStatus();
                return [document.querySelector('#samples').textContent,
                        document.querySelector('#stop').hidden];
            }""")
            self.assertEqual(after_late_reply, ["", True])

            with page.expect_response(lambda r: urlsplit(r.url).path == "/api/action") as started:
                start.click()
            accepted = started.value
            boot = page.request.get(self.base + "/api/state").json()["boot"]
            self.assertNotEqual(boot, old_boot)
            self.assertEqual(parse_qs(urlsplit(accepted.url).query)["boot"], [boot])
            self.assertEqual((accepted.status, accepted.json()), (200, {"ok": True}))
            expect(page.locator("#samples")).to_contain_text("°C")

            self.shutdown(self.process)
            expect(page.locator("#network")).to_have_text("设备连接中断", timeout=15000)
            expect(stop).to_be_disabled()
            expect(page.locator("#slots .row").first).to_contain_text("上次读数")
            browser.close()


if __name__ == "__main__":
    unittest.main()
