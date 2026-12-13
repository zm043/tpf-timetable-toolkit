#ifndef TPF_TIMETABLE_TOOLKIT_CSV_EXPORT_TAB_H
#define TPF_TIMETABLE_TOOLKIT_CSV_EXPORT_TAB_H

#include "project/project_config.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

namespace tpft {

struct CsvSheetTask {
    QString sourceXlsxPath;
    QString sourceDisplayName;
    QString sheetName;
    QString targetCsvName;
    bool ok = false;
    QString errorReason;
};

class CsvExportTab : public QWidget {
    Q_OBJECT

public:
    explicit CsvExportTab(const ProjectConfig& config,
                          const QJsonObject* preloadedRoot = nullptr,
                          QWidget* parent = nullptr);

    static bool validateSheetFileName(const QString& sheetName, QString* outReason = nullptr);

private slots:
    void onBrowseListFile();
    void onBrowseOutputDir();
    void onUseListDirAsOutput();
    void onOpenOutputDir();
    void onScanListClicked();
    void onExportAllCsvClicked();

private:
    void initDefaultPaths(const QJsonObject* preloadedRoot);
    bool scanListFile(bool showMessageOnError);
    void refreshPreviewTable();
    void appendLog(const QString& line);

    ProjectConfig m_config;

    QLineEdit* m_listPathEdit = nullptr;
    QLineEdit* m_outputDirEdit = nullptr;
    QCheckBox* m_bomCheck = nullptr;
    QPushButton* m_scanBtn = nullptr;
    QPushButton* m_exportBtn = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QTableWidget* m_previewTable = nullptr;
    QPlainTextEdit* m_logView = nullptr;

    QVector<CsvSheetTask> m_tasks;
    QStringList m_scanErrors;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_CSV_EXPORT_TAB_H
