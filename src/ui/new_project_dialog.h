#ifndef TPF_TIMETABLE_TOOLKIT_NEW_PROJECT_DIALOG_H
#define TPF_TIMETABLE_TOOLKIT_NEW_PROJECT_DIALOG_H

#include "project/project_config.h"

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;

namespace tpft {

class NewProjectDialog : public QDialog {
    Q_OBJECT

public:
    explicit NewProjectDialog(QWidget* parent = nullptr);

    ProjectConfig createdProject() const;

private slots:
    void onBrowseProjectDir();
    void onBrowseSaveFile();
    void onCreateClicked();
    void updatePreviewPath();

private:
    static QString detectDefaultSaveDir();
    static bool isValidProjectFileName(const QString& name, QString* reason);

    QLineEdit* m_nameEdit = nullptr;
    QRadioButton* m_tpf2Radio = nullptr;
    QRadioButton* m_tpf3Radio = nullptr;
    QLineEdit* m_dirEdit = nullptr;
    QLineEdit* m_saveEdit = nullptr;
    QLabel* m_previewLabel = nullptr;
    QPushButton* m_createBtn = nullptr;

    ProjectConfig m_result;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_NEW_PROJECT_DIALOG_H
