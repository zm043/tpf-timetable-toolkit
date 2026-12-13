#ifndef TPF_TIMETABLE_TOOLKIT_I18N_H
#define TPF_TIMETABLE_TOOLKIT_I18N_H

#include <QString>

namespace tpft::i18n {

enum class Language {
    ZhCN,
    EnUS
};

// Loads persisted language preference from QSettings (defaults to ZhCN).
void init();

Language currentLanguage();
bool isEnglish();
void setLanguage(Language lang);
void toggleLanguage();

// Pick localized string directly by active language.
inline QString tr(const char* zhUtf8, const char* enUtf8) {
    return isEnglish() ? QString::fromUtf8(enUtf8) : QString::fromUtf8(zhUtf8);
}

inline QString tr(const QString& zh, const QString& en) {
    return isEnglish() ? en : zh;
}

}  // namespace tpft::i18n

#endif  // TPF_TIMETABLE_TOOLKIT_I18N_H
