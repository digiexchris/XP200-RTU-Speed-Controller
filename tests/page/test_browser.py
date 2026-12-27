# SPDX-License-Identifier: MIT
"""Uses the page in a real browser, served by the panel's own code with a simulated drive
(tests/page/app). Needs Playwright and its browser, and is skipped without them:

    pip install playwright && playwright install --with-deps chromium-headless-shell
"""

import os
import pathlib
import re
import subprocess
import time
import urllib.request

import pytest

playwright = pytest.importorskip("playwright.sync_api")
expect = playwright.expect

ROOT = pathlib.Path(__file__).resolve().parents[2]
PORT = int(os.environ.get("PANEL_TEST_PORT", "8080"))  # so that several runs can work at once
URL = f"http://127.0.0.1:{PORT}"
STANDARD = "xp200-panel"
OWN = "tool post 7"


@pytest.fixture(scope="session")
def program():
    folder = ROOT / f"build/page{PORT}"
    subprocess.run(["west", "build", "-p", "auto", "-b", "native_sim", "-d", folder, ROOT / "tests/page/app", "--", f"-DCONFIG_PANEL_WEB_PORT={PORT}"], check=True, stdout=subprocess.DEVNULL)
    return folder / "zephyr/zephyr.exe"


@pytest.fixture
def panel(program, tmp_path):
    """The panel with nothing stored. Returns a function that starts it again."""
    running = []

    def start():
        for process in running:
            process.kill()
            process.wait()
        running[:] = [subprocess.Popen([program, f"-flash={tmp_path / 'flash.bin'}"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)]
        for _ in range(100):
            try:
                urllib.request.urlopen(URL, timeout=1).close()
                return
            except OSError:
                time.sleep(0.1)
        raise RuntimeError("The panel doesn't answer")

    start()
    yield start
    for process in running:
        process.kill()
        process.wait()


@pytest.fixture(scope="session")
def browser():
    with playwright.sync_playwright() as p:
        browser = p.chromium.launch()
        yield browser
        browser.close()


@pytest.fixture
def page(panel, browser):
    context = browser.new_context(viewport={"width": 390, "height": 844}, has_touch=True)
    page = context.new_page()
    page.set_default_timeout(8000)
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.goto(URL)
    yield page
    context.close()
    assert errors == []


def log_in(page, password):
    page.fill("#login-password", password)
    page.click("#login button")


def log_in_first_time(page):
    log_in(page, STANDARD)
    page.fill("#first-password", OWN)
    page.fill("#first-again", OWN)
    page.click("#first button.main")
    expect(page.locator("#app")).to_be_visible()
    expect(page.locator("#state-name")).to_have_text("Stopped")


def open_tab(page, name):
    page.click(f"[data-tab={name}]")


def test_password(page):
    log_in(page, "wrong one")
    expect(page.locator("#login-problem")).to_have_text("Wrong password")
    log_in(page, STANDARD)
    expect(page.locator("#first")).to_be_visible()
    page.click("#first-later")
    expect(page.locator("#state-mode")).to_contain_text("Only looking")
    open_tab(page, "parameters")
    expect(page.locator("#p5")).to_be_disabled()

    open_tab(page, "settings")
    page.click("#logout")
    log_in(page, STANDARD)
    page.fill("#first-password", OWN)
    page.fill("#first-again", OWN + "!")
    page.click("#first button.main")
    expect(page.locator("#first-problem")).to_have_text("The two new passwords differ")
    page.fill("#first-again", OWN)
    page.click("#first button.main")
    expect(page.locator("#state-mode")).to_have_text("")

    page.reload()
    expect(page.locator("#app")).to_be_visible()


def test_password_is_kept(page, panel):
    log_in_first_time(page)
    panel()
    page.reload()
    log_in(page, STANDARD)
    expect(page.locator("#login-problem")).to_have_text("Wrong password")
    log_in(page, OWN)
    expect(page.locator("#app")).to_be_visible()


def test_status(page):
    log_in_first_time(page)
    expect(page.locator("#speed")).to_have_text("0")
    expect(page.locator("#selected")).to_have_text("Selected: 10%, 300 rpm")
    # Only the wired panel starts the motor.
    assert page.locator("#status button:visible").count() == 0


def save(page):
    page.click("#review")
    page.click("#dialog-ok")


def test_change_a_parameter(page):
    log_in_first_time(page)
    open_tab(page, "parameters")
    expect(page.locator("#p5")).to_have_value("50")
    expect(page.locator("#p4")).to_be_disabled()
    expect(page.locator("#p137")).to_be_disabled()
    expect(page.locator("#p9")).to_have_count(0)
    page.uncheck("#only-speed")
    expect(page.locator("#p9")).to_be_visible()
    expect(page.locator("#p40")).to_be_disabled()

    page.fill("#filter", "loop gain")
    expect(page.locator(".parameter")).to_have_count(2)
    page.fill("#p5", "9999")
    expect(page.locator(".was").first).to_have_text("Pr005 has to be from 1 to 3000")
    expect(page.locator("#review")).to_be_disabled()
    page.fill("#p5", "65")
    expect(page.locator(".was").first).to_have_text("In the drive: 50")
    page.click("#review")
    expect(page.locator("#dialog td").nth(1)).to_have_text("50 → 65 Hz")
    page.click("#dialog-ok")
    expect(page.locator("#state-name")).to_have_text("Saving the drive's new parameters")
    expect(page.locator("#parameters-note")).to_have_text("Saved in the drive.", timeout=20000)
    expect(page.locator("#p5")).to_have_value("65")
    expect(page.locator("#save-bar")).to_be_hidden()
    expect(page.locator("#state-name")).to_have_text("Stopped")
    open_tab(page, "log")
    expect(page.locator("#log-text")).to_contain_text("The drive has its new parameters")


def test_what_the_drive_does_not_take(page):
    log_in_first_time(page)
    open_tab(page, "parameters")
    page.uncheck("#only-speed")
    for button, value in (("retry", None), ("undo", "50"), ("keep", "65")):
        page.fill("#p5", "65")
        page.fill("#p71", "-77")
        save(page)
        expect(page.locator("#state-name")).to_have_text("The drive didn't take Pr071", timeout=20000)
        expect(page.locator("#unfinished th")).to_have_text(["Parameter", "Config", "Drive"])
        rows = page.locator("#unfinished tbody tr")
        expect(rows).to_have_count(2)
        expect(rows.nth(0).locator("td")).to_have_text([re.compile("^Pr005 "), "65", "65"])
        expect(rows.nth(1).locator("td")).to_have_text([re.compile("^Pr071 "), "-77", "0"])
        expect(page.locator("#review")).to_be_disabled()
        if button == "retry":
            page.click("#unfinished-retry")
            expect(page.locator("#state-name")).to_have_text("Saving the drive's new parameters")
            expect(page.locator("#state-name")).to_have_text("The drive didn't take Pr071", timeout=20000)
            page.click("#unfinished-undo")
            value = "50"
        else:
            page.click(f"#unfinished-{button}")
        expect(page.locator("#state-name")).to_have_text("Stopped", timeout=20000)
        expect(page.locator("#unfinished")).to_be_hidden()
        page.click("#read")
        expect(page.locator("#p5")).to_have_value(value)
        expect(page.locator("#p71")).to_have_value("0")


def test_saving_goes_on_without_the_page(page, panel):
    log_in_first_time(page)
    open_tab(page, "parameters")
    page.fill("#p5", "65")
    save(page)
    expect(page.locator("#state-name")).to_have_text("Saving the drive's new parameters")
    panel()  # even without power; the simulated drive loses its changes too
    page.reload()
    log_in(page, OWN)
    expect(page.locator("#state-name")).to_have_text("Stopped", timeout=20000)
    open_tab(page, "parameters")
    expect(page.locator("#p5")).to_have_value("65")


def test_says_when_the_drive_has_to_restart(page):
    log_in_first_time(page)
    open_tab(page, "parameters")
    page.uncheck("#only-speed")
    page.fill("#p38", "1")
    save(page)
    expect(page.locator("#restart-drive")).to_be_visible(timeout=20000)
    expect(page.locator("#state-name")).to_have_text("Switch the drive off and on again")
    expect(page.locator("#restart-drive")).to_be_hidden(timeout=20000)
    expect(page.locator("#state-name")).to_have_text("Stopped")
    page.click("#read")
    expect(page.locator("#p38")).to_have_value("1")
    expect(page.locator("#p153")).to_have_value("50")


def test_csv_there_and_back(page, tmp_path):
    log_in_first_time(page)
    open_tab(page, "parameters")
    expect(page.locator("#p5")).to_have_value("50")
    with page.expect_download() as download:
        page.click("#download")
    text = pathlib.Path(download.value.path()).read_text()
    assert re.search(r"^Pr005,Speed loop gain,50,Hz,1 to 3000,50,", text, re.M)
    assert re.search(r"^Pr040,Position smoothing,,", text, re.M)

    file = tmp_path / "changed.csv"
    file.write_text(text.replace("Pr005,Speed loop gain,50", "Pr005,Speed loop gain,70").replace("Pr006,Speed loop integral time,20", "Pr006,Speed loop integral time,0"))
    page.set_input_files("#upload-file", file)
    expect(page.locator("#parameters-note")).to_contain_text("1 of its values differ")
    expect(page.locator("#import-problems li")).to_have_text(["Pr006 has to be from 1 to 1000"])
    expect(page.locator(".parameter")).to_have_count(1)
    expect(page.locator("#p5")).to_have_value("70")
    page.click("#review")
    page.click("#dialog-cancel")
    page.click("#discard")
    expect(page.locator("#save-bar")).to_be_hidden()


def test_gears_change_the_speeds_shown(page, panel):
    log_in_first_time(page)
    open_tab(page, "gears")
    page.fill("#reduction-output", "3")
    page.fill("#reduction-input", "5")
    for name, turns in (("Low", "4"), ("High", "1")):
        page.click("#gear-add")
        line = page.locator("#gear-list .gear-line").last
        line.locator(".gear-name").fill(name)
        line.locator(".gear-input").fill(turns)
    page.click("#gear-save")
    expect(page.locator("#gears-note")).to_have_text("Saved.")
    open_tab(page, "status")
    expect(page.locator("#gear")).to_have_text("Gear: Low")
    expect(page.locator("#selected")).to_have_text("Selected: 10%, 45 rpm")
    page.click("#gear-next")
    expect(page.locator("#gear")).to_have_text("Gear: High")
    expect(page.locator("#selected")).to_have_text("Selected: 10%, 180 rpm")

    time.sleep(3)
    panel()
    page.reload()
    log_in(page, OWN)
    expect(page.locator("#gear")).to_have_text("Gear: High")


def test_alarm(page):
    log_in_first_time(page)
    open_tab(page, "commands")
    page.fill("#command", "set 70 100")
    page.click("#command-form button")
    expect(page.locator("#state-name")).to_have_text("Alarm 29: torque too high for too long (Pr070 to Pr072). Press the alarm clear button.", timeout=20000)


def test_commands(page):
    log_in_first_time(page)
    open_tab(page, "commands")
    page.click("[data-command=status]")
    expect(page.locator("#command-text")).to_contain_text("Alarm code: 0")
    expect(page.locator("#command-text")).to_contain_text("Network: no Wi-Fi")
    page.click("[data-command=inputs]")
    expect(page.locator("#command-text")).to_contain_text("E-stop: closed (released)")


def test_choose_a_network(page):
    """This computer has no Wi-Fi that the panel could use, so the answers are made up."""
    page.route("**/networks", lambda route: route.fulfill(body="-45,secured,Shop\n-70,open,Cafe\n"))
    log_in_first_time(page)
    open_tab(page, "settings")
    choices = page.locator("#network-list option")
    expect(choices).to_have_text(["Choose one, or type its name below", "Shop (strong)", "Cafe (fair, no password)"])

    page.select_option("#network-list", "Shop")
    expect(page.locator("#network-name")).to_have_value("Shop")
    page.click("#network-form button.main")
    expect(page.locator("#dialog")).to_be_hidden()  # it needs a password
    page.fill("#network-password", "carbide insert")
    page.select_option("#network-list", "Cafe")
    expect(page.locator("#network-password")).to_have_value("")
    page.click("#network-form button.main")
    page.click("#dialog-cancel")

    # A hidden one.
    page.fill("#network-name", "Back office")
    expect(page.locator("#network-list")).to_have_value("")
    page.fill("#network-password", "carbide insert")
    page.click("#network-form button.main")
    page.click("#dialog-cancel")
    open_tab(page, "log")
    open_tab(page, "settings")
    expect(page.locator("#network-name")).to_have_value("Back office")


def test_no_networks_found(page):
    log_in_first_time(page)
    open_tab(page, "settings")
    expect(page.locator("#network-name")).to_be_enabled()
    expect(page.locator("#network-choice")).to_be_hidden()


def test_settings(page, tmp_path):
    log_in_first_time(page)
    open_tab(page, "settings")
    page.fill("#network-name", "Shop")
    page.fill("#network-password", "carbide insert")
    page.click("#network-form button.main")
    page.click("#dialog-cancel")
    open_tab(page, "log")
    open_tab(page, "settings")
    expect(page.locator("#network-name")).to_have_value("Shop")
    page.click("#network-none")
    page.click("#dialog-cancel")
    open_tab(page, "log")
    open_tab(page, "settings")
    expect(page.locator("#network-name")).to_have_value("")

    file = tmp_path / "spindle-panel-native_sim.bin"
    for content, problem in ((b"nonsense", "This isn't a firmware for this panel"),
                             (b"\0spindle-panel esp32s3_devkitc 1.0.0\0", "This firmware is for the board esp32s3_devkitc, but this one is native_sim")):
        file.write_bytes(content)
        page.set_input_files("#firmware-file", file)
        page.click("#firmware-form button.main")
        expect(page.locator("#problem")).to_have_text(problem)
    file.write_bytes(b"\0spindle-panel native_sim 1.0.0\0")
    page.set_input_files("#firmware-file", file)
    page.click("#firmware-form button.main")
    page.click("#dialog-ok")
    expect(page.locator("#problem")).to_have_text("This part could not be written")  # no bootloader here
    expect(page.locator("#state-mode")).to_have_text("")


def test_narrow_screens_do_not_scroll_sideways(page):
    log_in_first_time(page)
    for name in ("status", "parameters", "gears", "log", "commands", "settings"):
        open_tab(page, name)
        time.sleep(0.3)
        assert page.evaluate("document.documentElement.scrollWidth") <= 390, name
