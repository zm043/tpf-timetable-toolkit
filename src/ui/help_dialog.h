#ifndef TPF_TIMETABLE_TOOLKIT_HELP_DIALOG_H
#define TPF_TIMETABLE_TOOLKIT_HELP_DIALOG_H

#include <QDialog>
#include <QString>
#include <QVector>

class QLabel;
class QComboBox;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTextBrowser;

namespace tpft {

struct HelpDocEntry {
    QString id;
    QString titleZh;
    QString titleEn;
    QString resourcePathZh;
    QString resourcePathEn;
};

class HelpDialog : public QDialog {
    Q_OBJECT

public:
    explicit HelpDialog(QWidget* parent = nullptr);

    void openSection(const QString& docId);

private:
    void populateDocs();
    void refreshLanguageUi();
    void loadDocByIndex(int index);
    void updateSearchResults(const QString& query);
    void jumpTo(int position);
    void applyGitHubStyle(int bodyPx);
    static QString preprocessMarkdown(const QString& rawMarkdown, bool english);

    QVector<HelpDocEntry> m_docs;
    QListWidget* m_results = nullptr;
    QComboBox* m_sections = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QListWidget* m_tocList = nullptr;
    QTextBrowser* m_viewer = nullptr;
    QLabel* m_tocHeader = nullptr;
    QLabel* m_tocSub = nullptr;
    QLabel* m_headerTitle = nullptr;
    QLabel* m_fontSizeLabel = nullptr;
    QPushButton* m_langBtn = nullptr;
    QPushButton* m_prevBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;
    int m_currentIndex = -1;
    int m_bodyFontPx = 15;
    bool m_english = false;
    QStringList m_searchTexts;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_HELP_DIALOG_H
