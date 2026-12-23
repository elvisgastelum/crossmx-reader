"""The fork's reading-stats strings (STR_RS_*) form one frozen block in English and Spanish."""
from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from gen_i18n import parse_yaml_file

TRANSLATIONS = ROOT / "lib/I18n/translations"
PREFIX = "STR_RS_"

# Frozen key list. Adding, removing or renaming a key is a deliberate change to this list.
FROZEN_KEYS = (
    "STR_RS_HOME_ENTRY",
    "STR_RS_MENU_TITLE",
    "STR_RS_THIS_DEVICE",
    "STR_RS_ALL_DEVICES",
    "STR_RS_RHYTHM",
    "STR_RS_FINISHED_BOOKS",
    "STR_RS_BOOK_STATS",
    "STR_RS_SLEEP_FULL",
    "STR_RS_SLEEP_BAND",
    "STR_RS_SLEEP_CUSTOM_BAND",
    "STR_RS_TODAY",
    "STR_RS_AVG_7_DAY",
    "STR_RS_READING_STREAK",
    "STR_RS_TOTAL_TIME",
    "STR_RS_LAST_7_DAYS",
    "STR_RS_MINUTES",
    "STR_RS_SESSIONS",
    "STR_RS_AVG_SESSION",
    "STR_RS_LONGEST_SESSION",
    "STR_RS_PAGES_TURNED",
    "STR_RS_PAGES_PER_MIN",
    "STR_RS_BOOKS_FINISHED",
    "STR_RS_READING_SINCE",
    "STR_RS_SYNCED_AT",
    "STR_RS_SYNCED_AT_ONE",
    "STR_RS_UPLOADED_AT",
    "STR_RS_UPLOAD_FAILED",
    "STR_RS_NOT_UPLOADED",
    "STR_RS_THIS_WEEK",
    "STR_RS_CURRENT_STREAK",
    "STR_RS_LONGEST_STREAK",
    "STR_RS_TOTALS",
    "STR_RS_READING_DAYS",
    "STR_RS_FINISHED_THIS_YEAR",
    "STR_RS_DEVICES",
    "STR_RS_OTHER_DEVICES",
    "STR_RS_THIS_DEVICE_TAG",
    "STR_RS_SCOPE_THIS_DEVICE",
    "STR_RS_SCOPE_ALL_DEVICES",
    "STR_RS_SYNCING",
    "STR_RS_TIME_OF_DAY",
    "STR_RS_MORNING",
    "STR_RS_AFTERNOON",
    "STR_RS_EVENING",
    "STR_RS_NIGHT",
    "STR_RS_READER_MORNING",
    "STR_RS_READER_AFTERNOON",
    "STR_RS_READER_EVENING",
    "STR_RS_READER_NIGHT",
    "STR_RS_RHYTHM_SHARE",
    "STR_RS_DAY_OF_WEEK",
    "STR_RS_LAST_12_WEEKS",
    "STR_RS_STREAK_BEST",
    "STR_RS_LESS",
    "STR_RS_MORE",
    "STR_RS_FINISHED_SUMMARY",
    "STR_RS_NEWEST_FIRST",
    "STR_RS_FINISHED",
    "STR_RS_STARTED",
    "STR_RS_DAYS_TO_FINISH",
    "STR_RS_READING_TIME",
    "STR_RS_MOSTLY_READ",
    "STR_RS_MINUTES_PER_WEEK",
    "STR_RS_MINUTES_PER_DAY",
    "STR_RS_WEEK_SHORT",
    "STR_RS_OF_READING",
    "STR_RS_DAY_STREAK",
    "STR_RS_AVG_7_DAY_SHORT",
    "STR_RS_THIS_WEEK_SHORT",
    "STR_RS_FINISHED_SHORT",
    "STR_RS_CURRENTLY_READING",
    "STR_RS_OF_THIS_BOOK",
    "STR_RS_TODAY_SHORT",
    "STR_RS_NO_SESSIONS",
    "STR_RS_NO_FINISHED",
    "STR_RS_SYNC_NOT_SET_UP",
    "STR_RS_NEVER_SYNCED",
    "STR_RS_SYNC_SIGN_IN_FAILED",
    "STR_RS_SYNC_UNSUPPORTED",
    "STR_RS_SYNC_FAILED",
    "STR_RS_CLOCK_NOT_SET",
    "STR_RS_SLEEP_NO_BOOK",
    "STR_RS_SLEEP_NO_COVER",
    "STR_RS_SLEEP_NO_IMAGE",
    "STR_RS_ACTION_REFRESH",
    "STR_RS_ACTION_SYNC",
    "STR_RS_ACTION_OPEN_SYNC_SETTINGS",
    "STR_RS_MONTH_1",
    "STR_RS_MONTH_2",
    "STR_RS_MONTH_3",
    "STR_RS_MONTH_4",
    "STR_RS_MONTH_5",
    "STR_RS_MONTH_6",
    "STR_RS_MONTH_7",
    "STR_RS_MONTH_8",
    "STR_RS_MONTH_9",
    "STR_RS_MONTH_10",
    "STR_RS_MONTH_11",
    "STR_RS_MONTH_12",
    "STR_RS_WEEKDAY_1",
    "STR_RS_WEEKDAY_2",
    "STR_RS_WEEKDAY_3",
    "STR_RS_WEEKDAY_4",
    "STR_RS_WEEKDAY_5",
    "STR_RS_WEEKDAY_6",
    "STR_RS_WEEKDAY_7",
    "STR_RS_DATE_LONG",
    "STR_RS_DURATION_HM",
    "STR_RS_DURATION_M",
    "STR_RS_DAYS",
    "STR_RS_CLOCK_GETTING_TIME",
    "STR_RS_CLOCK_TIME_TIMEOUT",
    "STR_RS_ESTIMATED_NOTE",
    "STR_RS_NEVER_SYNCED_NOTE",
    "STR_RS_CLOCK_CHECK_ACCEPTED",
    "STR_RS_CLOCK_CHECK_CORRECTED",
    "STR_RS_CLOCK_SET_TIME",
    "STR_RS_CLOCK_SET_DATE",
    "STR_RS_CLOCK_HOUR",
    "STR_RS_CLOCK_MINUTE",
    "STR_RS_CLOCK_DAY",
    "STR_RS_CLOCK_MONTH",
    "STR_RS_CLOCK_YEAR",
    "STR_RS_CLOCK_AM",
    "STR_RS_CLOCK_PM",
    "STR_RS_CLOCK_INVALID_DATE",
    "STR_RS_CLOCK_SET_DONE",
    "STR_RS_CLOCK_SET_DATED",
    "STR_RS_CLOCK_SET_REJECTED",
    "STR_RS_CLOCK_SET_FAILED",
    "STR_RS_CLOCK_SET_HELD_FAILED",
    "STR_RS_KEEP_CLOCK",
    "STR_RS_CLOCK_LAST_SYNC",
    "STR_RS_CLOCK_LAST_SYNC_OFF",
    "STR_RS_CLOCK_SLEEP_BATTERY",
    "STR_RS_SYNCING_DEVICE",
    "STR_RS_SYNC_MOVED",
    "STR_RS_SYNC_CONTINUE_THERE",
    "STR_RS_SYNC_STAY_HERE",
    "STR_RS_CATCHING_UP",
    "STR_RS_ALL_CAUGHT_UP",
    "STR_RS_NOT_SYNCED",
    "STR_RS_YOUR_PLACE_IN",
    "STR_RS_READING_STATISTICS",
    "STR_RS_PRESS_POWER_TO_SKIP",
    "STR_RS_NO_WIFI_OPENING_BOOK",
    "STR_RS_OPENING_BOOK",
    "STR_RS_READ_FURTHER",
    "STR_RS_CONTINUE_AT",
    "STR_RS_STAY_AT",
    "STR_RS_GO_BACK_TO",
    "STR_RS_LAST_READ",
    "STR_RS_LAST_READ_TODAY",
    "STR_RS_LAST_READ_YESTERDAY",
    "STR_RS_WHERE_YOU_LEFT_IT",
    "STR_RS_SYNCED",
    "STR_RS_TIMELINE",
    "STR_RS_ALL_TIME",
    "STR_RS_UNTITLED_BOOK",
    "STR_RS_YESTERDAY",
    "STR_RS_DATE_SHORT",
    "STR_RS_MONTH_YEAR",
    "STR_RS_NO_DATE",
    "STR_RS_RANGE",
    "STR_RS_TIME_HM",
    "STR_RS_TIME_M",
    "STR_RS_BOOKS",
    "STR_RS_ONE_BOOK",
    "STR_RS_ONE_DAY",
    "STR_RS_NO_READING",
    "STR_RS_CUT_DAYS",
    "STR_RS_CUT_READERS",
    "STR_RS_HELD_HIDDEN",
)

# printf conversions (%% included) and named {tokens} substituted by the caller.
PLACEHOLDER_RE = re.compile(r"%(?:%|[-+#0]*\d*(?:\.\d+)?(?:hh|h|ll|l|z)?[diouxXcs])|\{[a-z]+\}")


def load(language):
    return parse_yaml_file(str(TRANSLATIONS / f"{language}.yaml"))


def file_keys(language):
    """Keys in file order (parse_yaml_file returns a dict in insertion order)."""
    return list(load(language))


# The keys added after the baseline; they must be the tail of FROZEN_KEYS.
NEW_KEYS = (
    "STR_RS_KEEP_CLOCK",
    "STR_RS_CLOCK_LAST_SYNC",
    "STR_RS_CLOCK_LAST_SYNC_OFF",
    "STR_RS_CLOCK_SLEEP_BATTERY",
    "STR_RS_SYNCING_DEVICE",
    "STR_RS_SYNC_MOVED",
    "STR_RS_SYNC_CONTINUE_THERE",
    "STR_RS_SYNC_STAY_HERE",
    "STR_RS_CATCHING_UP",
    "STR_RS_ALL_CAUGHT_UP",
    "STR_RS_NOT_SYNCED",
    "STR_RS_YOUR_PLACE_IN",
    "STR_RS_READING_STATISTICS",
    "STR_RS_PRESS_POWER_TO_SKIP",
    "STR_RS_NO_WIFI_OPENING_BOOK",
    "STR_RS_OPENING_BOOK",
    "STR_RS_READ_FURTHER",
    "STR_RS_CONTINUE_AT",
    "STR_RS_STAY_AT",
    "STR_RS_GO_BACK_TO",
    "STR_RS_LAST_READ",
    "STR_RS_LAST_READ_TODAY",
    "STR_RS_LAST_READ_YESTERDAY",
    "STR_RS_WHERE_YOU_LEFT_IT",
    "STR_RS_SYNCED",
    "STR_RS_TIMELINE",
    "STR_RS_ALL_TIME",
    "STR_RS_UNTITLED_BOOK",
    "STR_RS_YESTERDAY",
    "STR_RS_DATE_SHORT",
    "STR_RS_MONTH_YEAR",
    "STR_RS_NO_DATE",
    "STR_RS_RANGE",
    "STR_RS_TIME_HM",
    "STR_RS_TIME_M",
    "STR_RS_BOOKS",
    "STR_RS_ONE_BOOK",
    "STR_RS_ONE_DAY",
    "STR_RS_NO_READING",
    "STR_RS_CUT_DAYS",
    "STR_RS_CUT_READERS",
    "STR_RS_HELD_HIDDEN",
)

# Baseline is commit 69c6f563. Each list was printed from `git show 69c6f563:<path>` with the
# helpers below and pasted as a literal, so this test never calls git. An upstream merge that
# adds a setting, field, sync key or store must add its name to the matching list on purpose.
BASELINE_SETTING_KEYS = set("""
    backShortToFileBrowser characterSpacing clockDst clockFormat clockHasBeenSynced clockShowHeader clockTimezone
    clockUtcOffsetQ doublePwrBtn edgeLightSwipes embeddedStyle extraParagraphSpacing fadingFix focusReadingEnabled
    fontFamily fontSize frontButtonFollowOrientation frontlightBrightness frontlightOn frontlightRestoreOnWake
    frontlightWarmth hapticIntensity hideBatteryPercentage hyphenationEnabled imageRendering koHeader1Name
    koHeader1Value koHeader2Name koHeader2Value koMatchMethod koPassword koSendMetadata koServerType koServerUrl
    koSyncBehavior koSyncClippings koSyncOnSleep koUsername libraryRecentOpenedOnly libraryUseMetadata lineHeight
    longPressButtonBehavior longPressMenuFunction moveFinishedToReadFolder opdsDownloadFolder opdsFilenameFormat
    orientation pageTurnGesture paragraphAlignment paragraphIndentSpaces pluginHubPromptHidden pluginsEnabled
    previousPageGesture publisherFonts quickResumeSleepScreen readerMenuStyle refreshFrequency
    removeReadBooksFromRecents screenInverted screenMargin shortPwrBtn showFileExtensions showHiddenFiles
    sideButtonFollowOrientation sideButtonLayout sleepScreen sleepScreenCoverFilter sleepScreenCoverMode
    sleepTimeoutMinutes slideSwitchAction statusBarBattery statusBarBookProgressPercentage statusBarChapterPageCount
    statusBarClock statusBarProgressBar statusBarProgressBarThickness statusBarTitle tapForReaderMenu
    textAntiAliasing tiltPageTurn touchReaderControls uiTheme vibration vocabularyHistoryEnabled wordSpacing
    xtcStatusBarMode
""".split())
BASELINE_SETTING_FIELDS = set("""
    backShortToFileBrowser ble characterSpacing clockDst clockFormat clockHasBeenSynced clockShowInHeader
    clockTimezone clockUtcOffsetQ dictionaryName doublePwrBtn edgeLightSwipes embeddedStyle extraParagraphSpacing
    fadingFix focusReadingEnabled fontFamily fontPointSize frontButtonBack frontButtonConfirm
    frontButtonFollowOrientation frontButtonLayout frontButtonLeft frontButtonRight frontlightBrightness
    frontlightOn frontlightRestoreOnWake frontlightWarmth hapticIntensity hideBatteryPercentage
    homeButtonDoubleTapAction homeButtonLongPressAction homeButtonTapAction hyphenationEnabled imageRendering
    keyboardLayouts language libraryRecentOpenedOnly libraryUseMetadata lineSpacing longPressButtonBehavior
    longPressMenuFunction moveFinishedToReadFolder opdsDownloadFolder opdsFilenameFormat orientation pageTurnGesture
    paragraphAlignment paragraphIndentSpaces pluginHubPromptHidden pluginsEnabled previousPageGesture publisherFonts
    quickResumeSleepScreen readerMenuStyle refreshFrequency removeReadBooksFromRecents screenInverted screenMargin
    sdFontFamilyName sdFontIdResolver sdFontResolverCtx shortPwrBtn showFileExtensions showHiddenFiles
    showReaderMenu sideButtonFollowOrientation sideButtonLayout sleepScreen sleepScreenCoverFilter
    sleepScreenCoverMode sleepTimeoutMinutes slideSwitchAction statusBarBattery statusBarBookProgressPercentage
    statusBarChapterPageCount statusBarClock statusBarProgressBar statusBarProgressBarThickness statusBarTitle
    textAntiAliasing tiltPageTurn touchReaderControls uiFontFamilyName uiTheme vibration vocabularyHistoryEnabled
    wordSpacing xtcStatusBarMode
""".split())
BASELINE_SYNC_KEYS = set("""
    cfgVersion headers matchMethod password_obf sendMetadata serverType serverUrl syncBehavior syncClippings
    syncOnSleep username
""".split())
NEW_SYNC_KEYS = {"autoSyncSet"}  # the one-time switch-on of Automatic Sync on the X4
BASELINE_STORES = set("""
    CrossPointSettings CrossPointState KOReaderCredentialStore LcpPassphraseStore OpdsServerStore OpdsTokenStore
    RecentBooksStore WifiCredentialStore
""".split())

COMMENT_OR_STRING_RE = re.compile(r'"(?:\\.|[^"\\])*"|//[^\n]*|/\*.*?\*/', re.S)
MEMBER_SKIP_RE = re.compile(r"(?:friend|using|typedef|enum|struct|class|template)\b")


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def strip_comments(text):
    """Remove // and /* */ comments; string literals are kept."""
    return COMMENT_OR_STRING_RE.sub(lambda m: "" if m.group(0).startswith("/") else m.group(0), text)


def factory_calls(text):
    """Each SettingInfo::<Kind>(...) call as (kind, top-level arguments); calls may span lines."""
    text = strip_comments(text)
    calls = []
    for match in re.finditer(r"SettingInfo::(\w+)\(", text):
        args, current, depth = [], "", 0
        for ch in text[match.end():]:
            if ch in "([{":
                depth += 1
            elif ch in ")]}":
                if depth == 0:
                    break
                depth -= 1
            elif ch == "," and depth == 0:
                args.append(current.strip())
                current = ""
                continue
            current += ch
        calls.append((match.group(1), args + [current.strip()]))
    return calls


def setting_keys(texts):
    """JSON key of every factory call: its single string-literal argument."""
    keys = []
    for text in texts:
        for _, args in factory_calls(text):
            keys += [arg[1:-1] for arg in args if re.fullmatch(r'"\w+"', arg)]
    return keys


def scope_text(text, start):
    """Top-level text of the braces opened just before start; nested blocks become ';'."""
    out, depth = [], 1
    for ch in text[start:]:
        if ch == "{":
            if depth == 1:
                out.append(";")
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                break
        elif depth == 1:
            out.append(ch)
    return "".join(out)


def data_members(text, class_name):
    """Names of the non-static, non-constexpr data members declared directly in class_name."""
    text = strip_comments(text)
    match = re.search(rf"\bclass {class_name}\b[^{{;]*\{{", text)
    names = set()
    for statement in scope_text(text, match.end()).split(";"):
        statement = re.sub(r"\b(?:public|private|protected)\s*:", " ", statement).strip()
        head = statement.split("=", 1)[0]
        if not head or "(" in head or MEMBER_SKIP_RE.match(head):
            continue
        if re.search(r"\b(?:static|constexpr)\b", head):
            continue
        found = re.search(r"(\w+)\s*(?:\[[^\]]*\]\s*)*$", head)
        if found:
            names.add(found.group(1))
    return names


def to_json_keys(text):
    """Keys written as doc["..."] inside KOReaderCredentialStore::toJson."""
    body = strip_comments(text)
    start = body.index("KOReaderCredentialStore::toJson(")
    end = body.index("KOReaderCredentialStore::fromJson(")
    return re.findall(r'doc\["(\w+)"\]', body[start:end])


def persistable_stores():
    """Names of classes that derive from PersistableStore<...> in .h files under src/ and lib/."""
    names = set()
    for folder in ("src", "lib"):
        for path in (ROOT / folder).rglob("*.h"):
            text = strip_comments(path.read_text(encoding="utf-8"))
            names |= set(re.findall(r"\bclass\s+(\w+)\s*:\s*public\s+PersistableStore<", text))
    return names


class CrossmxStringsTest(unittest.TestCase):
    def test_frozen_list_has_no_duplicates(self):
        self.assertEqual(len(FROZEN_KEYS), len(set(FROZEN_KEYS)))

    def test_block_matches_frozen_list_in_order(self):
        for language in ("english", "spanish"):
            with self.subTest(language=language):
                keys = file_keys(language)
                rs_keys = [k for k in keys if k.startswith(PREFIX)]
                self.assertEqual(tuple(rs_keys), FROZEN_KEYS)

    def test_block_is_last_and_contiguous(self):
        for language in ("english", "spanish"):
            with self.subTest(language=language):
                keys = file_keys(language)
                self.assertEqual(tuple(keys[-len(FROZEN_KEYS):]), FROZEN_KEYS)

    def test_no_reset_keys(self):
        for language in ("english", "spanish"):
            with self.subTest(language=language):
                self.assertFalse([k for k in load(language) if k.startswith(PREFIX + "RESET")])

    def test_values_are_non_empty_and_trimmed(self):
        for language in ("english", "spanish"):
            values = load(language)
            for key in FROZEN_KEYS:
                with self.subTest(language=language, key=key):
                    self.assertTrue(values[key].strip())
                    self.assertEqual(values[key], values[key].strip())

    def test_placeholders_match_between_english_and_spanish(self):
        english = load("english")
        spanish = load("spanish")
        for key in FROZEN_KEYS:
            with self.subTest(key=key):
                en = PLACEHOLDER_RE.findall(english[key])
                es = PLACEHOLDER_RE.findall(spanish[key])
                if any(p.startswith("{") for p in en):
                    # Named tokens may be reordered (EN month-first, ES day-first).
                    self.assertEqual(sorted(en), sorted(es))
                else:
                    # printf arguments are positional, so order must match.
                    self.assertEqual(en, es)

    def test_named_tokens_and_printf_are_not_mixed(self):
        for language in ("english", "spanish"):
            values = load(language)
            for key in FROZEN_KEYS:
                found = PLACEHOLDER_RE.findall(values[key])
                with self.subTest(language=language, key=key):
                    named = [p for p in found if p.startswith("{")]
                    self.assertFalse(named and len(named) != len(found))

    def test_date_long_uses_named_tokens(self):
        for language in ("english", "spanish"):
            with self.subTest(language=language):
                value = load(language)["STR_RS_DATE_LONG"]
                self.assertEqual(sorted(re.findall(r"\{[a-z]+\}", value)), ["{day}", "{month}", "{year}"])
                self.assertNotIn("%", value)

    def test_weekdays_are_iso_and_unique(self):
        for language in ("english", "spanish"):
            values = load(language)
            days = [values[f"STR_RS_WEEKDAY_{i}"] for i in range(1, 8)]
            with self.subTest(language=language):
                self.assertEqual(len(set(days)), 7)
                self.assertTrue(all(len(day) == 2 for day in days))
        english = [load("english")[f"STR_RS_WEEKDAY_{i}"] for i in range(1, 8)]
        spanish = [load("spanish")[f"STR_RS_WEEKDAY_{i}"] for i in range(1, 8)]
        self.assertEqual(english, ["Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"])
        self.assertEqual(spanish, ["Lu", "Ma", "Mi", "Ju", "Vi", "Sá", "Do"])

    def test_printf_strings_have_no_stray_percent(self):
        for language in ("english", "spanish"):
            values = load(language)
            for key in FROZEN_KEYS:
                value = values[key]
                if not any(p.startswith("%") and p != "%%" for p in PLACEHOLDER_RE.findall(value)):
                    continue
                with self.subTest(language=language, key=key):
                    self.assertNotIn("%", PLACEHOLDER_RE.sub("", value))


class NewSettingTest(unittest.TestCase):
    SETTINGS_FILES = ("src/SettingsList.cpp", "src/SettingsList.h")

    def test_only_home_button_loop_has_no_literal_key(self):
        # The home-button loop takes its key from home_button::KEYS[i], so the literal scan skips it.
        texts = [read(path) for path in self.SETTINGS_FILES]
        keyless = [args[3] for text in texts for _, args in factory_calls(text)
                   if not any(re.fullmatch(r'"\w+"', arg) for arg in args)]
        self.assertEqual(keyless, ["home_button::KEYS[i]"])
        self.assertEqual(len(setting_keys(texts)), sum(len(factory_calls(t)) for t in texts) - 1)

    def test_setting_keys_add_only_keep_clock(self):
        current = set(setting_keys(read(path) for path in self.SETTINGS_FILES))
        self.assertEqual(current - BASELINE_SETTING_KEYS, {"keepClockInSleep"})
        self.assertEqual(BASELINE_SETTING_KEYS - current, set())

    def test_setting_fields_add_only_keep_clock(self):
        current = data_members(read("src/CrossPointSettings.h"), "CrossPointSettings")
        self.assertEqual(current - BASELINE_SETTING_FIELDS, {"keepClockInSleep"})
        self.assertEqual(BASELINE_SETTING_FIELDS - current, set())

    def test_sync_keys_match_baseline_and_keep_sync_behavior(self):
        current = to_json_keys(read("lib/KOReaderSync/KOReaderCredentialStore.cpp"))
        self.assertEqual(set(current), BASELINE_SYNC_KEYS | NEW_SYNC_KEYS)
        self.assertIn("syncBehavior", BASELINE_SYNC_KEYS)

    def test_persistable_stores_match_baseline(self):
        self.assertEqual(persistable_stores(), BASELINE_STORES)

    def test_keep_clock_row_uses_its_string_id(self):
        calls = factory_calls(read("src/SettingsList.cpp"))
        rows = [args for _, args in calls if '"keepClockInSleep"' in args]
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0][0], "StrId::STR_RS_KEEP_CLOCK")

    def test_keep_clock_string_text(self):
        self.assertEqual(load("english")["STR_RS_KEEP_CLOCK"], "Keep clock during sleep")
        self.assertEqual(load("spanish")["STR_RS_KEEP_CLOCK"], "Mantener el reloj al suspender")

    def test_new_keys_repeat_no_english_text(self):
        english = load("english")
        # The Spanish text of the upstream key ends with a period, so the time inside a line needs its own key.
        repeated = {"STR_RS_TIME_M": ["STR_SLEEP_TIMER_VALUE_FORMAT"]}
        for key in NEW_KEYS:
            with self.subTest(key=key):
                expected = repeated.get(key, []) + [key]
                self.assertEqual([k for k, text in english.items() if text == english[key]], expected)

    def test_reworded_strings(self):
        english = load("english")
        self.assertEqual(english["STR_SYNC_ON_SLEEP"], "Automatic Sync")
        self.assertEqual(english["STR_RS_NO_FINISHED"], "No finished books yet. A book counts when you reach 98%.")
        self.assertNotIn("all devices", english["STR_RS_NEVER_SYNCED"])

    def test_new_keys_are_last_of_frozen_block(self):
        self.assertEqual(FROZEN_KEYS[-len(NEW_KEYS):], NEW_KEYS)

    def test_new_keys_exist_in_english_and_spanish(self):
        for language in ("english", "spanish"):
            keys = file_keys(language)
            for key in NEW_KEYS:
                with self.subTest(language=language, key=key):
                    self.assertIn(key, keys)

    def test_new_keys_absent_from_other_languages(self):
        looked = 0
        for path in sorted(TRANSLATIONS.glob("*.yaml")):
            if path.stem in ("english", "spanish"):
                continue
            looked += 1
            with self.subTest(file=path.name):
                # scripts/gen_i18n.py, not these yaml files, fills an empty key from English.
                self.assertFalse([k for k in parse_yaml_file(str(path)) if k.startswith(PREFIX)])
        self.assertGreater(looked, 30)


if __name__ == "__main__":
    unittest.main()
