#ifndef TPFT_UI_ABOUT_DIALOG_H
#define TPFT_UI_ABOUT_DIALOG_H

#include <QString>

class QWidget;

namespace tpft {

void showAboutDialog(QWidget* parent = nullptr);

// Show the bundled CHANGELOG.md dialog.
// When highlightVersion is non-empty, initially shows only that version's section
// with a button to toggle the full changelog history.
void showChangelogDialog(QWidget* parent = nullptr,
                         const QString& highlightVersion = QString());

// Checks QSettings("App/lastSeenVersion") against the running version.
// On upgrade (non-empty previous version < current version), schedules
// showChangelogDialog() once and persists the new version.
void maybeShowPostUpdateChangelog(QWidget* parent);

}  // namespace tpft

#endif  // TPFT_UI_ABOUT_DIALOG_H
