#include "ui.h"

#include "battery.h"
#include "device.h"
#include "log.h"
#include "storage.h"
#include "style.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Below this, and not charging, a card repair is refused (and so will be
// anything that writes the flash): running out of battery halfway through
// leaves it half written.
#define MIN_BATTERY_PCT 20

static lv_group_t *group;
static lv_obj_t *scr;
static lv_timer_t *screen_timer; // the current screen's refresh, if any

// main screen
static lv_obj_t *lbl_card, *bat_icon;

static void show_main(void);
static void show_advanced(void);
static bool battery_ok(void);
static bool battery_low(int *percent);

// ---------------------------------------------------------------------------
// Building blocks

static void screen_reset(void) {
	if (screen_timer) {
		lv_timer_delete(screen_timer);
		screen_timer = NULL;
	}
	lv_group_remove_all_objs(group);
	lv_obj_clean(scr);
	lbl_card = bat_icon = NULL;
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, lv_color_t color) {
	lv_obj_t *l = lv_label_create(parent);
	lv_label_set_text(l, text);
	lv_obj_set_width(l, LV_PCT(100));
	lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_style_text_font(l, font, 0);
	lv_obj_set_style_text_color(l, color, 0);
	return l;
}

typedef void (*action_fn)(void);

// Button actions run from lv_async_call, after the click event is over: most
// of them replace the screen, and deleting the button whose event is being
// delivered is not something to do from inside that event.
static void async_run(void *fn) { ((action_fn)fn)(); }

static void click_cb(lv_event_t *e) { lv_async_call(async_run, lv_event_get_user_data(e)); }

// Where Back, Cancel and Power (LV_KEY_ESC) lead: the menu the current
// screen was reached from, set by that menu (show_main, show_advanced).
// Power does nothing on the main menu and during a card repair
// (back_allowed); on the Advanced menu it is its Back.
static bool back_allowed;
static bool on_advanced;
static void go_back(void);

static void back_to_main(void *unused) {
	(void)unused;
	if (back_allowed) {
		if (on_advanced) {
			show_main();
		} else {
			go_back();
		}
	}
}

static action_fn back_to;
static void go_back(void) { (back_to ? back_to : show_main)(); }

static void key_cb(lv_event_t *e) {
	if (lv_event_get_key(e) == LV_KEY_ESC && back_allowed) {
		lv_async_call(back_to_main, NULL);
	}
}

// Rows and buttons in the player's style (settingsrow.c, confirm.c): cards
// in the surface colour with 12 px corners, no shadow, flat when pressed;
// the main action accent-filled, a destructive one red. The side keys move a
// focus that has to be seen from arm's length: an accent ring.
#define CARD_RADIUS 12
#define BTN_H 72
static int32_t btn_height = BTN_H; // the main menu's rows are taller; page() resets it

static void card_style(lv_obj_t *b, lv_color_t bg, lv_color_t fg) {
	lv_obj_set_style_bg_color(b, bg, 0);
	lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
	lv_obj_set_style_text_color(b, fg, 0);
	lv_obj_set_style_radius(b, CARD_RADIUS, 0);
	lv_obj_set_style_shadow_width(b, 0, 0);
	lv_obj_set_style_border_width(b, 0, 0);
	lv_obj_set_style_bg_color(b, S.card_pressed, LV_STATE_PRESSED);
	lv_obj_set_style_transform_width(b, 0, LV_STATE_PRESSED);
	lv_obj_set_style_transform_height(b, 0, LV_STATE_PRESSED);
	lv_obj_set_style_border_color(b, S.accent, LV_STATE_FOCUS_KEY);
	lv_obj_set_style_border_width(b, 3, LV_STATE_FOCUS_KEY);
	lv_obj_set_style_outline_width(b, 0, LV_STATE_FOCUS_KEY);
	lv_obj_set_style_pad_hor(b, 20, 0);
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, action_fn fn, bool danger) {
	lv_obj_t *b = lv_button_create(parent);
	lv_obj_set_size(b, LV_PCT(100), btn_height);
	card_style(b, danger ? S.destructive : S.card, danger ? S.on_accent : S.text);
	if (danger) {
		lv_obj_set_style_bg_color(b, lv_color_darken(S.destructive, LV_OPA_20), LV_STATE_PRESSED);
		lv_obj_set_style_border_color(b, S.text, LV_STATE_FOCUS_KEY); // the accent may be red-ish too
	}
	lv_obj_t *l = lv_label_create(b);
	lv_label_set_text(l, text);
	lv_obj_set_style_text_font(l, F24, 0);
	lv_obj_center(l);
	lv_obj_add_event_cb(b, click_cb, LV_EVENT_CLICKED, (void *)fn);
	lv_obj_add_event_cb(b, key_cb, LV_EVENT_KEY, NULL);
	lv_group_add_obj(group, b);
	return b;
}

// The one action a screen is there for: accent-filled.
static lv_obj_t *button_primary(lv_obj_t *parent, const char *text, action_fn fn) {
	lv_obj_t *b = button(parent, text, fn, false);
	lv_obj_set_style_bg_color(b, S.accent, 0);
	lv_obj_set_style_text_color(b, S.on_accent, 0);
	lv_obj_set_style_bg_color(b, lv_color_darken(S.accent, LV_OPA_20), LV_STATE_PRESSED);
	lv_obj_set_style_border_color(b, S.text, LV_STATE_FOCUS_KEY);
	return b;
}

// A menu row: the name on the left, and a chevron when it opens a page.
static lv_obj_t *row(lv_obj_t *parent, const char *text, action_fn fn, bool chevron) {
	lv_obj_t *b = button(parent, text, fn, false);
	lv_obj_t *l = lv_obj_get_child(b, 0);
	lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
	if (chevron) {
		lv_obj_t *c = lv_label_create(b);
		lv_label_set_text(c, LV_SYMBOL_RIGHT);
		lv_obj_set_style_text_font(c, F20, 0);
		lv_obj_set_style_text_color(c, S.dim, 0);
		lv_obj_align(c, LV_ALIGN_RIGHT_MID, 0, 0);
	}
	return b;
}

static lv_obj_t *page(const char *title) {
	screen_reset();
	back_allowed = true;
	on_advanced = false;
	btn_height = BTN_H;
	lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_all(scr, 24, 0);
	lv_obj_set_style_pad_row(scr, 16, 0);
	label(scr, title, F32, S.text);
	return scr;
}

// ---------------------------------------------------------------------------
// Messages and confirmations

static action_fn pending_action;

static void show_message(const char *title, const char *text) {
	page(title);
	label(scr, text, F24, S.text);
	lv_group_focus_obj(button(scr, "Back", go_back, false));
}

static void confirm_yes(void) {
	action_fn fn = pending_action;
	pending_action = NULL;
	if (fn) {
		fn();
	}
}

static void confirm(const char *title, const char *text, const char *yes, action_fn fn) {
	pending_action = fn;
	page(title);
	label(scr, text, F24, S.text);
	button(scr, yes, confirm_yes, true);
	// Focus starts on Cancel: a stray Play press does nothing harmful.
	lv_group_focus_obj(button(scr, "Cancel", go_back, false));
}

// ---------------------------------------------------------------------------
// Actions

static void reboot_system(void) { device_reboot(); }

static void reboot_bootloader(void) { device_reboot_bootloader(); }

static void poweroff(void) { device_poweroff(); }

static void confirm_bootloader(void) {
	confirm("Reboot to U-Boot",
			"Restarts into U-Boot, for its boot menu and USB fastboot.",
			"Reboot to U-Boot", reboot_bootloader);
}

// Placeholders: what the recovery is meant to do on the Walkman, not
// written yet. Each says so on a page of its own.
static void not_yet(const char *title) {
	show_message(title, "Not available yet on the Walkman.");
}

static void install(void) { not_yet("Install update"); }
static void show_reset(void) { not_yet("Factory reset"); }
static void show_backup(void) { not_yet("Back up partitions"); }
static void show_restore(void) { not_yet("Restore backup"); }

// ---------------------------------------------------------------------------
// Main screen

// "inserted, 32 GB": the card's capacity in decimal units, as cards are sold
// (a 32 GB card is 31.9e9 bytes and reads 32 GB); one decimal below 10 GB.
static void card_status(char *out, size_t size) {
	if (!storage_card_present()) {
		snprintf(out, size, "none");
		return;
	}
	long long bytes = storage_card_size();
	if (bytes <= 0) {
		snprintf(out, size, "inserted");
	} else if (bytes < 1000000000LL) {
		snprintf(out, size, "inserted, %lld MB", (bytes + 500000) / 1000000);
	} else if (bytes < 10000000000LL) {
		snprintf(out, size, "inserted, %.1f GB", (double)bytes / 1e9);
	} else {
		snprintf(out, size, "inserted, %lld GB", (bytes + 500000000) / 1000000000);
	}
}

static void refresh_status(lv_timer_t *t) {
	(void)t;
	if (!lbl_card) {
		return;
	}
	char card[48];
	card_status(card, sizeof(card));
	if (storage_card_present() && storage_writes_blocked()) {
		snprintf(card + strlen(card), sizeof(card) - strlen(card), ", not repaired");
	}
	lv_label_set_text_fmt(lbl_card, "Card: %s", card);
	battery_t b;
	battery_read(&b);
	if (bat_icon) {
		battery_widget_set(bat_icon, b.capacity, b.charging);
	}
}

// True when the battery is known to be under MIN_BATTERY_PCT and not
// charging; `percent` gets the level. An unknown level is not low.
static bool battery_low(int *percent) {
	battery_t b;
	battery_read(&b);
	*percent = b.capacity;
	return b.capacity >= 0 && b.capacity < MIN_BATTERY_PCT && !b.charging;
}

// False, with the reason on screen, when the battery is too low for a card
// repair.
static bool battery_ok(void) {
	int percent;
	if (battery_low(&percent)) {
		char msg[128];
		snprintf(msg, sizeof(msg), "The battery is at %d%%. Charge it to %d%% or plug in USB first.", percent,
				 MIN_BATTERY_PCT);
		show_message("Battery low", msg);
		return false;
	}
	return true;
}


// ---------------------------------------------------------------------------
// Repairing the card
//
// At start-up a card left dirty is not repaired without asking: the question
// comes before the menu, and the same repair is in the Advanced menu. Under
// MIN_BATTERY_PCT without a charger it is not offered. A card that is not
// repaired is only read: storage_set_writable() refuses it.

static action_fn after_repair; // where the start-up question or the repair leads

static void repair_continue(void) {
	action_fn next = after_repair ? after_repair : show_main;
	after_repair = NULL;
	back_to = NULL; // the question's Power-is-Skip ends with it
	next();
}

// Runs fsck with its page on screen. It blocks the interface for as long as
// it takes, which is the point: nothing here can power the player off or
// start anything else meanwhile.
static void run_repair(void) {
	page("Repairing the microSD card");
	back_allowed = false;
	label(scr, "Do not turn the player off or remove the card.", F24, S.warn);
	label(scr, "This can take a few minutes; please wait.", F24, S.text);
	lv_refr_now(NULL);

	int rc = storage_repair();

	page(rc == 0 ? "Card repaired" : "Card not repaired");
	back_allowed = false;
	if (rc == 0) {
		label(scr, "The microSD card was checked and repaired.", F24, S.ok);
	} else {
		storage_block_writes(true);
		label(scr,
			  rc > 0 ? "The repair could not fix everything. The card can still be read, but nothing is written "
					   "to it: try again, or repair it on a computer."
					 : "The card could not be checked; see the log. It can still be read, but nothing is written "
					   "to it.",
			  F24, S.err);
	}
	lv_group_focus_obj(button_primary(scr, "Continue", repair_continue));
}

static void repair_skip(void) {
	LOG("card: repair skipped, the card stays read-only");
	storage_block_writes(true);
	repair_continue();
}

// The start-up question, for a card marked dirty.
static void show_card_question(void) {
	int percent;
	if (battery_low(&percent)) {
		LOG("card: not repaired, the battery is at %d%%", percent);
		storage_block_writes(true);
		page("Cannot repair the card");
		back_allowed = false;
		char msg[320];
		snprintf(msg, sizeof(msg),
				 "The microSD card was not removed safely last time, but the battery is at %d%%. Charge it to %d%% "
				 "or plug in USB, then use Advanced, Repair microSD card. Until then the card is only read.",
				 percent, MIN_BATTERY_PCT);
		label(scr, msg, F24, S.text);
		lv_group_focus_obj(button_primary(scr, "Continue", repair_continue));
		return;
	}
	page("Repair the microSD card?");
	back_to = repair_skip; // Power: Skip
	label(scr,
		  "It was not removed safely last time. The repair can take a few minutes. If you skip it, the card is only "
		  "read until it is repaired (Advanced, Repair microSD card).",
		  F24, S.text);
	lv_obj_t *repair = button_primary(scr, "Repair", run_repair);
	button(scr, "Skip", repair_skip, false);
	lv_group_focus_obj(repair);
}

// From the Advanced menu: the same repair, asked for.
static void repair_from_menu(void) {
	if (!battery_ok()) {
		return;
	}
	after_repair = show_advanced;
	run_repair();
}

static void confirm_repair(void) {
	if (!storage_card_present()) {
		show_message("Repair microSD card", "There is no card.");
		return;
	}
	confirm("Repair microSD card",
			"Checks the card's file system and repairs what it finds. This can take a few minutes; do not turn the "
			"player off or remove the card meanwhile.",
			"Repair", repair_from_menu);
}

static void show_main(void) {
	page("Zee's Recovery");
	lv_obj_set_style_text_color(lv_obj_get_child(scr, 0), S.accent_text, 0); // the title, in the accent
	back_allowed = false;
	back_to = show_main;
	// Five rows as tall as the screen leaves room for, up to 100 px.
	int32_t vres = lv_display_get_vertical_resolution(lv_obj_get_display(scr));
	btn_height = (vres - 172) / 5 - 8;
	btn_height = btn_height > 100 ? 100 : btn_height < 64 ? 64 : btn_height;
	lv_obj_set_style_pad_row(scr, 8, 0);
	char head[96];
	snprintf(head, sizeof(head), "%s  %s", DEVICE_NAME, ZEES_RECOVERY_VERSION);
	label(scr, head, F20, S.dim);
	lbl_card = label(scr, "", F20, S.dim);

	// The battery, as the player's top bar draws it, in the title's corner:
	// floating, so the column's layout leaves it alone.
	bat_icon = battery_widget_create(scr);
	lv_obj_set_floating(bat_icon, true);
	lv_obj_align(bat_icon, LV_ALIGN_TOP_RIGHT, 0, (lv_font_get_line_height(F32) - 38) / 2);

	lv_obj_t *first = row(scr, "Install update", install, true);
	row(scr, "Factory reset", show_reset, true);
	row(scr, "Advanced", show_advanced, true);
	row(scr, "Reboot to system", reboot_system, false);
	row(scr, "Power off", poweroff, false);
	lv_group_focus_obj(first);

	refresh_status(NULL);
	screen_timer = lv_timer_create(refresh_status, 2000, NULL);
}

// The Advanced menu: what is for development or for taking the player apart,
// kept off the main menu.
static void show_advanced(void) {
	page("Advanced");
	on_advanced = true;
	back_to = show_advanced;
	lv_obj_t *first = row(scr, "Back up partitions", show_backup, true);
	row(scr, "Restore backup", show_restore, true);
	row(scr, "Reboot to U-Boot", confirm_bootloader, true);
	if (storage_card_present()) {
		row(scr, "Repair microSD card", confirm_repair, true);
	}
	button(scr, "Back", show_main, false);
	lv_group_focus_obj(first);
}

void ui_init(lv_display_t *disp, lv_indev_t *keys) {
	lv_theme_t *th = lv_theme_default_init(disp, S.accent, S.destructive, S.dark, F24);
	lv_display_set_theme(disp, th);
	scr = lv_screen_active();
	lv_obj_set_style_bg_color(scr, S.bg, 0);
	group = lv_group_create();
	lv_group_set_wrap(group, true);
	if (keys) {
		lv_indev_set_group(keys, group);
	}
	if (storage_card_dirty(3)) {
		after_repair = show_main;
		show_card_question();
	} else {
		show_main();
	}
}
