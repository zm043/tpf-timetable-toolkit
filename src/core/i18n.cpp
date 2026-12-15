#include "core/i18n.h"

#include <QSettings>

namespace tpft::i18n {

namespace {

const QString kLangSettingsKey = QStringLiteral("App/language");
Language g_currentLang = Language::ZhCN;
bool g_initialized = false;

}  // namespace

void init() {
    if (g_initialized) return;
    g_initialized = true;
    const QString saved = QSettings().value(kLangSettingsKey, QStringLiteral("zh_CN")).toString();
    g_currentLang = (saved == QStringLiteral("en_US") || saved == QStringLiteral("en"))
                        ? Language::EnUS
                        : Language::ZhCN;
}

Language currentLanguage() {
    if (!g_initialized) init();
    return g_currentLang;
}

bool isEnglish() {
    return currentLanguage() == Language::EnUS;
}

void setLanguage(Language lang) {
    g_initialized = true;
    g_currentLang = lang;
    QSettings().setValue(kLangSettingsKey,
                         lang == Language::EnUS ? QStringLiteral("en_US") : QStringLiteral("zh_CN"));
}

void toggleLanguage() {
    setLanguage(isEnglish() ? Language::ZhCN : Language::EnUS);
}

}  // namespace tpft::i18n
