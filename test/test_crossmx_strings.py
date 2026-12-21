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
    "STR_RS_SYNC_STAY_HERE",)

# printf conversions (%% included) and named {tokens} substituted by the caller.
PLACEHOLDER_RE = re.compile(r"%(?:%|[-+#0]*\d*(?:\.\d+)?(?:hh|h|ll|l|z)?[diouxXcs])|\{[a-z]+\}")


def load(language):
    return parse_yaml_file(str(TRANSLATIONS / f"{language}.yaml"))


def file_keys(language):
    """Keys in file order (parse_yaml_file returns a dict in insertion order)."""
    return list(load(language))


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


if __name__ == "__main__":
    unittest.main()
