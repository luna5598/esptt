"""Exercise the downloaded Windows app with the installed Edge browser."""
import os
import unittest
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


if __name__ == "__main__":
    unittest.main()
