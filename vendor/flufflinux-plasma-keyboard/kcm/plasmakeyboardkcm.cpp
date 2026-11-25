// Modified by FluffNet LLC, 2026-10-29.
/*
    SPDX-FileCopyrightText: 2025 Devin Lin <devin@kde.org>
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "plasmakeyboardkcm.h"
#include "../src/layoutpathhelper.h"

#include <qqml.h>
#include <QPointer>

#ifndef FLLM_KEYBOARD_SETTINGS_TEST
K_PLUGIN_CLASS_WITH_JSON(PlasmaKeyboardKcm, "kcm_plasmakeyboard.json")
#endif

PlasmaKeyboardKcm::PlasmaKeyboardKcm(QObject *parent, const KPluginMetaData &metaData)
    : KQuickManagedConfigModule(parent, metaData)
{
    initLayoutsPath();

    // clang-format off
    qmlRegisterSingletonInstance<PlasmaKeyboardSettings>(
        "org.kde.plasma.keyboard.settings",
        1,
        0,
        "PlasmaKeyboardSettings",
        PlasmaKeyboardSettings::self()
    );
    // clang-format on

    load();
}

bool PlasmaKeyboardKcm::soundEnabled() const {return fllm_keyboard_settings_value(m_state.get(),0);}
void PlasmaKeyboardKcm::setSoundEnabled(bool value) {if(fllm_keyboard_settings_set(m_state.get(),0,value))notify(1u<<0);}
bool PlasmaKeyboardKcm::vibrationEnabled() const {return fllm_keyboard_settings_value(m_state.get(),1);}
void PlasmaKeyboardKcm::setVibrationEnabled(bool value) {if(fllm_keyboard_settings_set(m_state.get(),1,value))notify(1u<<1);}
bool PlasmaKeyboardKcm::keyboardNavigationEnabled() const {return fllm_keyboard_settings_value(m_state.get(),2);}
void PlasmaKeyboardKcm::setKeyboardNavigationEnabled(bool value) {if(fllm_keyboard_settings_set(m_state.get(),2,value))notify(1u<<2);}
bool PlasmaKeyboardKcm::autoCapitalizationEnabled() const {return fllm_keyboard_settings_value(m_state.get(),3);}
void PlasmaKeyboardKcm::setAutoCapitalizationEnabled(bool value) {if(fllm_keyboard_settings_set(m_state.get(),3,value))notify(1u<<3);}
bool PlasmaKeyboardKcm::diacriticsPopupEnabled() const {return fllm_keyboard_settings_value(m_state.get(),4);}
void PlasmaKeyboardKcm::setDiacriticsPopupEnabled(bool value) {if(fllm_keyboard_settings_set(m_state.get(),4,value))notify(1u<<4);}
int PlasmaKeyboardKcm::diacriticsHoldThresholdMs() const {return fllm_keyboard_settings_value(m_state.get(),5);}
void PlasmaKeyboardKcm::setDiacriticsHoldThresholdMs(int value) {if(fllm_keyboard_settings_set(m_state.get(),5,value))notify(1u<<5);}
QStringList PlasmaKeyboardKcm::enabledLocales() const {
    QStringList result;
    for(size_t i=0;i<fllm_keyboard_settings_locale_count(m_state.get());++i)result.append(qtText(fllm_keyboard_settings_locale_at(m_state.get(),i)));
    return result;
}
void PlasmaKeyboardKcm::enableLocale(const QString &locale) {if(fllm_keyboard_settings_locale(m_state.get(),rustText(locale),true))notify(1u<<6);}
void PlasmaKeyboardKcm::disableLocale(const QString &locale) {if(fllm_keyboard_settings_locale(m_state.get(),rustText(locale),false))notify(1u<<6);}
bool PlasmaKeyboardKcm::isSaveNeeded() const {return fllm_keyboard_settings_dirty(m_state.get());}
void PlasmaKeyboardKcm::notify(uint32_t mask) {
    const QPointer<PlasmaKeyboardKcm> self(this);
    if(mask&(1u<<0))Q_EMIT soundEnabledChanged();
    if(!self)return;
    if(mask&(1u<<1))Q_EMIT vibrationEnabledChanged();
    if(!self)return;
    if(mask&(1u<<2))Q_EMIT keyboardNavigationEnabledChanged();
    if(!self)return;
    if(mask&(1u<<3))Q_EMIT autoCapitalizationEnabledChanged();
    if(!self)return;
    if(mask&(1u<<4))Q_EMIT diacriticsPopupEnabledChanged();
    if(!self)return;
    if(mask&(1u<<5))Q_EMIT diacriticsHoldThresholdMsChanged();
    if(!self)return;
    if(mask&(1u<<6))Q_EMIT enabledLocalesChanged();
    if(self)setNeedsSave(fllm_keyboard_settings_dirty(m_state.get()));
}
void PlasmaKeyboardKcm::load() {
    const auto settings=PlasmaKeyboardSettings::self();
    const int32_t values[]={settings->soundEnabled(),settings->vibrationEnabled(),settings->keyboardNavigationEnabled(),settings->autoCapitalizationEnabled(),settings->diacriticsPopupEnabled(),settings->diacriticsHoldThresholdMs()};
    const auto locales=settings->enabledLocales();
    QList<FllmText> names;for(const auto &name:locales)names.append(rustText(name));
    notify(fllm_keyboard_settings_load(m_state.get(),values,names.constData(),size_t(names.size())));
}
void PlasmaKeyboardKcm::save() {
    const QPointer<PlasmaKeyboardKcm> self(this);
    std::unique_ptr<FllmKeyboardSettingsSnapshot,decltype(&fllm_keyboard_settings_snapshot_free)> original(fllm_keyboard_settings_snapshot(m_state.get()),fllm_keyboard_settings_snapshot_free);
    const auto settings=PlasmaKeyboardSettings::self();
    QStringList locales;
    for(size_t i=0;i<fllm_keyboard_settings_snapshot_count(original.get());++i)locales.append(qtText(fllm_keyboard_settings_snapshot_locale(original.get(),i)));
    settings->setSoundEnabled(fllm_keyboard_settings_snapshot_value(original.get(),0));
    settings->setVibrationEnabled(fllm_keyboard_settings_snapshot_value(original.get(),1));
    settings->setKeyboardNavigationEnabled(fllm_keyboard_settings_snapshot_value(original.get(),2));
    settings->setAutoCapitalizationEnabled(fllm_keyboard_settings_snapshot_value(original.get(),3));
    settings->setDiacriticsPopupEnabled(fllm_keyboard_settings_snapshot_value(original.get(),4));
    settings->setDiacriticsHoldThresholdMs(fllm_keyboard_settings_snapshot_value(original.get(),5));
    settings->setEnabledLocales(locales);
    const bool success=settings->save();
    if(self)setNeedsSave(fllm_keyboard_settings_saved(m_state.get(),original.get(),success));
}
#ifndef FLLM_KEYBOARD_SETTINGS_TEST
#include "plasmakeyboardkcm.moc"
#endif
#include "moc_plasmakeyboardkcm.cpp"
