// fontguard.h - T-730: a MyGUI text with no font answers its font name with an empty name instead of crashing Kenshi's title
// screen; and the mod's table column headers are set to their font again after each of the game's font rebuilds. See
// fontguard.cpp; the pure rules are in src/common/fontguard.h.
#pragma once

namespace MyGUI { class Widget; }

namespace coop {

// Once, from InstallStore, before the title screen is built: finds MyGUI's EditText::getFontName, checks its body bytes and
// detours it. Logs one [FONTGUARD] line either way. MAIN THREAD.
void InstallFontGuard();

// Once, from InstallStore, beside InstallFontGuard: hooks the game's font rebuild (row ForgottenGui_changeFontSize, optional) so
// that after each rebuild the column header buttons of the PLAYERS and FALLEN tables are set to their font again - the game's own
// walk after a rebuild does not reach a table's HeaderPlace part. Logs one [FONTGUARD] line either way. MAIN THREAD.
void InstallFontHeaders();

// A table's (a MyGUI::MultiListBox's) HeaderPlace skin part - the widget its column header buttons are made in - or 0 when its
// skin has none (or table is 0). Widget::getSkinWidgetsByName("HeaderPlace"); the caller guards faults. MAIN THREAD.
MyGUI::Widget* TableHeaderPlace(MyGUI::Widget* table);

// One [FONTGUARD] line: how many times a text with no font was answered, and the font rebuilds' header counters (the `report`
// fan-out). Any thread.
void ReportFontGuard();

}
