/*
  HTML Tag for Notepad++ for Linux: replaces upstream's LocalizedPlugin.cpp. The editor has no
  localisation file (nativeLang.xml), so the menus stay in English (the default language id).
  This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
*/
#include "LocalizedPlugin.h"

void LocalizedPlugin::setLanguage() {}

path_t LocalizedPlugin::getNativeLangFile() const { return path_t(); }

bool LocalizedPlugin::supportsLocalizedPluginMenus() const noexcept { return false; }
