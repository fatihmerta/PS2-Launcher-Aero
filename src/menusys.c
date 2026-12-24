/*
  Copyright 2009, Ifcaro & volca
  Licenced under Academic Free License version 3.0
  Review OpenUsbLd README & LICENSE files for further details.
*/

#include "include/opl.h"
#include "include/menusys.h"
#include "include/iosupport.h"
#include "include/renderman.h"
#include "include/fntsys.h"
#include "include/lang.h"
#include "include/themes.h"
#include "include/textures.h"
#include "include/pad.h"
#include "include/gui.h"
#include "include/guigame.h"
#include "include/dia.h"
#include "include/system.h"
#include "include/ioman.h"
#include "include/sound.h"
#include "include/ethsupport.h"
#include "include/config.h"
#include "include/util.h"
#include "include/bdmsupport.h"
#include "include/hddsupport.h"
#include "httpclient.h"
#include <assert.h>
#include <delaythread.h>
#include <errno.h>
#include <fcntl.h>
#include <kernel.h>
#include <malloc.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum MENU_IDs {
    MENU_SETTINGS = 0,
    MENU_GFX_SETTINGS,
    MENU_AUDIO_SETTINGS,
    MENU_CONTROLLER_SETTINGS,
    MENU_OSD_LANGUAGE_SETTINGS,
    MENU_PARENTAL_LOCK,
    MENU_NET_CONFIG,
    MENU_NET_UPDATE,
    MENU_START_NBD,
    MENU_ABOUT,
    MENU_SAVE_CHANGES,
    MENU_EXIT,
    MENU_POWER_OFF
};

enum GAME_MENU_IDs {
    GAME_COMPAT_SETTINGS = 0,
    GAME_CHEAT_SETTINGS,
    GAME_GSM_SETTINGS,
    GAME_VMC_SETTINGS,
#ifdef PADEMU
    GAME_PADEMU_SETTINGS,
    GAME_PADMACRO_SETTINGS,
#endif
    GAME_OSD_LANGUAGE_SETTINGS,
    GAME_SAVE_CHANGES,
    GAME_TEST_CHANGES,
    GAME_REMOVE_CHANGES,
    GAME_RENAME_GAME,
    GAME_DELETE_GAME,
    GAME_PS5_MODE_BASE = 100,
    GAME_PS5_GSM_RESOLUTION = 120,
    GAME_PS5_VMC_MODE = 121,
    GAME_PS5_CHEAT_MODE = 122,
    GAME_PS5_PADEMU_MODE = 123,
};

#define PS5_SMB_SETTINGS_COUNT 11
#define PS5_CAROUSEL_REPEAT_DELAY 120
#define PS5_CAROUSEL_REPEAT_DELAY_FAST 100
#define PS5_APPS_SCAN_MAX_DEPTH 8

static int ps5CarouselHoldDirection = 0;
static clock_t ps5CarouselHoldStarted = 0;

// global menu variables
static menu_list_t *menu;
static menu_list_t *selected_item;

static int actionStatus;
static int itemConfigId;
static int itemConfigSourceId;
static config_set_t *itemConfig;
static item_list_t *itemConfigSupport;
static char itemConfigStartup[GAME_STARTUP_MAX];

static u8 parentalLockCheckEnabled = 1;

// "main menu submenu"
static submenu_list_t *mainMenu;
// active item in the main menu
static submenu_list_t *mainMenuCurrent;

// "game settings submenu"
static submenu_list_t *gameMenu;
// active item in game settings
static submenu_list_t *gameMenuCurrent;

static int ps5GameCompatMode;
static int ps5GameGSMResolution;
static int ps5GameVMCMode;    // 0=Off, 1=Generic (generic_0), 2=Per-Game (<ID>_0)
static int ps5GameCheatMode;  // 0=Global, 1=Off, 2=Auto-Enable, 3=Select Cheats
static int ps5GamePadEmuMode; // 0=Global, 1=Off(DS2), 2=USB, 3=Bluetooth
static char ps5GameExistingVMC[32];
extern int gPS5CarouselNavInterrupt;

static const char *ps5GameResolutionNames[] = {"Off (Default)", "NTSC 480i", "PAL 576i", "480p", "576p", "720p", "1080i"};
static const int ps5GameResolutionGSMModes[] = {0, 0, 2, 6, 7, 10, 11};
#define PS5_GAME_RESOLUTION_COUNT 7

static const char *ps5GameCompatNames[COMPAT_MODE_COUNT] = {
    "Accurate Reads (Mode 1)",
    "Synchronous Mode (Mode 2)",
    "Unhook Syscalls (Mode 3)",
    "Skip Videos (Mode 4)",
    "Emulate DVD-DL (Mode 5)",
    "Disable IGR (Mode 6)"
};

extern void rmDrawRoundedRect(int x, int y, int w, int h, int r, u64 color);
extern void rmDrawRoundedRectWide(int x, int y, int w, int h, int r, u64 color);

static submenu_list_t *appMenu;
static submenu_list_t *appMenuCurrent;

static s32 menuSemaId;
static s32 menuListSemaId = -1;
static ee_sema_t menuSema;

static void ps5GameOptionsLoad(config_set_t *configSet)
{
    int source = SETTINGS_GLOBAL;
    int enableGSM = 0;
    int gsmMode = 0;
    int cheatSource = SETTINGS_GLOBAL;
    int enableCheat = 0;
    int cheatMode = 0;
    int padSource = SETTINGS_GLOBAL;
    int enablePad = 0;
    int padSettings = 0;

    ps5GameCompatMode = 0;
    ps5GameGSMResolution = 0;
    ps5GameVMCMode = 0;
    ps5GameCheatMode = 0;
    ps5GamePadEmuMode = 0;
    ps5GameExistingVMC[0] = '\0';

    if (configSet == NULL)
        return;

    configGetInt(configSet, CONFIG_ITEM_COMPAT, &ps5GameCompatMode);

    // GSM Video Mode
    configGetInt(configSet, CONFIG_ITEM_GSMSOURCE, &source);
    if (source == SETTINGS_PERGAME) {
        configGetInt(configSet, CONFIG_ITEM_ENABLEGSM, &enableGSM);
        configGetInt(configSet, CONFIG_ITEM_GSMVMODE, &gsmMode);
        if (enableGSM) {
            int i;
            for (i = 1; i < PS5_GAME_RESOLUTION_COUNT; i++) {
                if (ps5GameResolutionGSMModes[i] == gsmMode) {
                    ps5GameGSMResolution = i;
                    break;
                }
            }
        }
    }

    // Virtual Memory Card (Slot 1)
    configGetVMC(configSet, ps5GameExistingVMC, sizeof(ps5GameExistingVMC), 0);
    if (ps5GameExistingVMC[0] != '\0') {
        if (strcasecmp(ps5GameExistingVMC, "generic_0") == 0)
            ps5GameVMCMode = 1;
        else
            ps5GameVMCMode = 2;
    }

    // Cheats (PS2RD)
    configGetInt(configSet, CONFIG_ITEM_CHEATSSOURCE, &cheatSource);
    if (cheatSource == SETTINGS_PERGAME) {
        configGetInt(configSet, CONFIG_ITEM_ENABLECHEAT, &enableCheat);
        configGetInt(configSet, CONFIG_ITEM_CHEATMODE, &cheatMode);
        if (!enableCheat)
            ps5GameCheatMode = 1;
        else
            ps5GameCheatMode = cheatMode ? 3 : 2;
    }

    // PADEMU (Wireless / USB Controller)
#ifdef PADEMU
    configGetInt(configSet, CONFIG_ITEM_PADEMUSOURCE, &padSource);
    if (padSource == SETTINGS_PERGAME) {
        configGetInt(configSet, CONFIG_ITEM_ENABLEPADEMU, &enablePad);
        configGetInt(configSet, CONFIG_ITEM_PADEMUSETTINGS, &padSettings);
        if (!enablePad)
            ps5GamePadEmuMode = 1;
        else
            ps5GamePadEmuMode = (padSettings & 0xFF) ? 3 : 2;
    }
#endif
}

static int drawPS5GameIconAndText(int iconId, const char *text, int font, int x, int y, u64 color)
{
    return thmDrawAeroIconAndText(iconId, text, font, x, y, color, 0x80);
}

static int drawPS5GameRightIconAndText(int iconId, const char *text, int font, int rightX, int y, u64 color)
{
    return thmDrawAeroRightIconAndText(iconId, text, font, rightX, y, color, 0x80);
}

static void ps5DrawLaunchLoadingTransition(void)
{
    GSTEXTURE *loader = thmGetTexture(LOADER_ICON);
    int screenW, screenH;
    int frame;

    rmGetScreenExtents(&screenW, &screenH);

    for (frame = 0; frame < 32; frame++) {
        int alpha;
        int loaderSize = 18;
        int loaderX = (screenW - 48 - (loaderSize / 2)) * 4 / rmGetAspectWidth();
        int loaderY = screenH - 47;
        float angle = (float)frame * 0.22f;

        if (frame < 10)
            alpha = (0x80 * frame) / 9;
        else if (frame < 20)
            alpha = 0x80;
        else
            alpha = 0x80 - ((0x80 * (frame - 20)) / 11);

        guiStartFrame();
        thmDrawAeroBackground();
        rmDrawRect(0, 0, screenW, screenH, GS_SETREG_RGBA(0xD8, 0xF6, 0xFF, alpha / 2));
        if (loader && loader->Mem && alpha > 0)
            rmDrawRotatedPixmap(loader, loaderX, loaderY, loaderSize, loaderSize, angle, GS_SETREG_RGBA(0x0E, 0x8A, 0xE6, alpha));
        guiEndFrame();
    }

    for (frame = 0; frame < 8; frame++) {
        guiStartFrame();
        rmDrawRect(0, 0, screenW, screenH, GS_SETREG_RGBA(0xD8, 0xF6, 0xFF, 0x80));
        guiEndFrame();
    }
}

static void ps5DrawAppLaunchTransition(void)
{
    GSTEXTURE *loader = thmGetTexture(LOADER_ICON);
    int screenW, screenH;
    int frame;

    rmGetScreenExtents(&screenW, &screenH);

    for (frame = 0; frame < 60; frame++) {
        int alpha;
        int loaderAlpha;
        int loaderSize = 18;
        int loaderX = (screenW - 48 - (loaderSize / 2)) * 4 / rmGetAspectWidth();
        int loaderY = screenH - 47;
        float angle = (float)frame * 0.22f;

        if (frame < 12)
            alpha = (0x80 * frame) / 11;
        else
            alpha = 0x80;

        if (frame < 12)
            loaderAlpha = (0x80 * frame) / 11;
        else if (frame < 48)
            loaderAlpha = 0x80;
        else
            loaderAlpha = 0x80 - ((0x80 * (frame - 48)) / 11);

        guiStartFrame();
        thmDrawAeroBackground();
        rmDrawRect(0, 0, screenW, screenH, GS_SETREG_RGBA(0xD8, 0xF6, 0xFF, alpha / 2));
        if (loader && loader->Mem && loaderAlpha > 0)
            rmDrawRotatedPixmap(loader, loaderX, loaderY, loaderSize, loaderSize, angle, GS_SETREG_RGBA(0x0E, 0x8A, 0xE6, loaderAlpha));
        guiEndFrame();
    }
}

static void ps5GameOptionsEnsureVMC(item_list_t *support)
{
    char vmcName[32];

    if (support == NULL || support->itemCheckVMC == NULL || ps5GameVMCMode == 0)
        return;

    if (ps5GameVMCMode == 1) {
        strncpy(vmcName, "generic_0", sizeof(vmcName) - 1);
    } else if (ps5GameExistingVMC[0] != '\0' && strcasecmp(ps5GameExistingVMC, "generic_0") != 0) {
        strncpy(vmcName, ps5GameExistingVMC, sizeof(vmcName) - 1);
    } else if (itemConfigStartup[0] != '\0') {
        snprintf(vmcName, sizeof(vmcName), "%s_0", itemConfigStartup);
    } else {
        strncpy(vmcName, "generic_0", sizeof(vmcName) - 1);
    }
    vmcName[sizeof(vmcName) - 1] = '\0';

    // Check if VMC file already exists; if not, create standard 8MB Virtual Memory Card automatically!
    if (support->itemCheckVMC(support, vmcName, 0) <= 0) {
        support->itemCheckVMC(support, vmcName, 8);
    }
}

static void ps5GameOptionsSave(config_set_t *configSet)
{
    if (configSet == NULL)
        return;

    if (ps5GameCompatMode != 0)
        configSetInt(configSet, CONFIG_ITEM_COMPAT, ps5GameCompatMode);
    else
        configRemoveKey(configSet, CONFIG_ITEM_COMPAT);

    // GSM Video Mode
    if (ps5GameGSMResolution == 0) {
        configRemoveKey(configSet, CONFIG_ITEM_GSMSOURCE);
        configRemoveKey(configSet, CONFIG_ITEM_ENABLEGSM);
        configRemoveKey(configSet, CONFIG_ITEM_GSMVMODE);
        configRemoveKey(configSet, CONFIG_ITEM_GSMXOFFSET);
        configRemoveKey(configSet, CONFIG_ITEM_GSMYOFFSET);
        configRemoveKey(configSet, CONFIG_ITEM_GSMFIELDFIX);
    } else {
        configSetInt(configSet, CONFIG_ITEM_GSMSOURCE, SETTINGS_PERGAME);
        configSetInt(configSet, CONFIG_ITEM_ENABLEGSM, 1);
        configSetInt(configSet, CONFIG_ITEM_GSMVMODE, ps5GameResolutionGSMModes[ps5GameGSMResolution]);
        configRemoveKey(configSet, CONFIG_ITEM_GSMXOFFSET);
        configRemoveKey(configSet, CONFIG_ITEM_GSMYOFFSET);
        configRemoveKey(configSet, CONFIG_ITEM_GSMFIELDFIX);
    }

    // Virtual Memory Card (Slot 1)
    if (ps5GameVMCMode == 0) {
        configRemoveVMC(configSet, 0);
    } else if (ps5GameVMCMode == 1) {
        configSetVMC(configSet, "generic_0", 0);
    } else {
        char vmcName[32];
        if (ps5GameExistingVMC[0] != '\0' && strcasecmp(ps5GameExistingVMC, "generic_0") != 0)
            strncpy(vmcName, ps5GameExistingVMC, sizeof(vmcName) - 1);
        else if (itemConfigStartup[0] != '\0')
            snprintf(vmcName, sizeof(vmcName), "%s_0", itemConfigStartup);
        else
            strncpy(vmcName, "generic_0", sizeof(vmcName) - 1);
        vmcName[sizeof(vmcName) - 1] = '\0';
        configSetVMC(configSet, vmcName, 0);
    }

    // Cheats (PS2RD)
    if (ps5GameCheatMode == 0) {
        configRemoveKey(configSet, CONFIG_ITEM_CHEATSSOURCE);
        configRemoveKey(configSet, CONFIG_ITEM_ENABLECHEAT);
        configRemoveKey(configSet, CONFIG_ITEM_CHEATMODE);
    } else {
        configSetInt(configSet, CONFIG_ITEM_CHEATSSOURCE, SETTINGS_PERGAME);
        if (ps5GameCheatMode == 1) {
            configRemoveKey(configSet, CONFIG_ITEM_ENABLECHEAT);
            configRemoveKey(configSet, CONFIG_ITEM_CHEATMODE);
        } else {
            configSetInt(configSet, CONFIG_ITEM_ENABLECHEAT, 1);
            configSetInt(configSet, CONFIG_ITEM_CHEATMODE, ps5GameCheatMode == 3 ? 1 : 0);
        }
    }

    // PADEMU (Wireless / USB Controller)
#ifdef PADEMU
    if (ps5GamePadEmuMode == 0) {
        configRemoveKey(configSet, CONFIG_ITEM_PADEMUSOURCE);
        configRemoveKey(configSet, CONFIG_ITEM_ENABLEPADEMU);
        configRemoveKey(configSet, CONFIG_ITEM_PADEMUSETTINGS);
    } else {
        configSetInt(configSet, CONFIG_ITEM_PADEMUSOURCE, SETTINGS_PERGAME);
        if (ps5GamePadEmuMode == 1) {
            configRemoveKey(configSet, CONFIG_ITEM_ENABLEPADEMU);
            configRemoveKey(configSet, CONFIG_ITEM_PADEMUSETTINGS);
        } else if (ps5GamePadEmuMode == 2) {
            configSetInt(configSet, CONFIG_ITEM_ENABLEPADEMU, 1);
            configSetInt(configSet, CONFIG_ITEM_PADEMUSETTINGS, (1 << 8) | (1 << 16));
        } else {
            configSetInt(configSet, CONFIG_ITEM_ENABLEPADEMU, 1);
            configSetInt(configSet, CONFIG_ITEM_PADEMUSETTINGS, 1 | (1 << 8) | (1 << 16));
        }
    }
#endif

    configSetInt(configSet, CONFIG_ITEM_CONFIGSOURCE, CONFIG_SOURCE_USER);
}

static void menuRenameGame(submenu_list_t **submenu)
{
    if (!selected_item->item->current) {
        return;
    }

    if (!gEnableWrite)
        return;

    item_list_t *support = selected_item->item->userdata;

    if (support) {
        if (support->itemRename) {
            if (menuCheckParentalLock() == 0) {
                sfxPlay(SFX_MESSAGE);
                int nameLength = support->itemGetNameLength(support, selected_item->item->current->item.id);
                char newName[nameLength];
                strncpy(newName, selected_item->item->current->item.text, nameLength);
                if (guiShowKeyboard(newName, nameLength)) {
                    guiSwitchScreen(GUI_SCREEN_MAIN);
                    submenuDestroy(submenu);

                    // Only rename the file if the name changed; trying to rename a file with a file name that hasn't changed can cause the file
                    // to be deleted on certain file systems.
                    if (strcmp(newName, selected_item->item->current->item.text) != 0) {
                        support->itemRename(support, selected_item->item->current->item.id, newName);
                        ioPutRequest(IO_MENU_UPDATE_DEFFERED, &support->mode);
                    }
                }
            }
        }
    } else
        guiMsgBox("NULL Support object. Please report", 0, NULL);
}

static void menuDeleteGame(submenu_list_t **submenu)
{
    if (!selected_item->item->current)
        return;

    if (!gEnableWrite)
        return;

    item_list_t *support = selected_item->item->userdata;

    if (support) {
        if (support->itemDelete) {
            if (menuCheckParentalLock() == 0) {
                if (guiMsgBox(_l(_STR_DELETE_WARNING), 1, NULL)) {
                    guiSwitchScreen(GUI_SCREEN_MAIN);
                    submenuDestroy(submenu);
                    support->itemDelete(support, selected_item->item->current->item.id);
                    ioPutRequest(IO_MENU_UPDATE_DEFFERED, &support->mode);
                }
            }
        }
    } else
        guiMsgBox("NULL Support object. Please report", 0, NULL);
}

static void _menuLoadConfig()
{
    WaitSema(menuSemaId);
    if (!itemConfig) {
        item_list_t *list = itemConfigSupport != NULL ? itemConfigSupport : selected_item->item->userdata;
        itemConfig = list->itemGetConfig(list, itemConfigSourceId);
    }
    actionStatus = 0;
    SignalSema(menuSemaId);
}

static void _menuSaveConfig()
{
    int result;

    WaitSema(menuSemaId);
    result = configWrite(itemConfig);
    itemConfigId = -1; // to invalidate cache and force reload
    itemConfigSourceId = -1;
    itemConfigSupport = NULL;
    itemConfigStartup[0] = '\0';
    actionStatus = 0;
    SignalSema(menuSemaId);

    if (!result)
        setErrorMessage(_STR_ERROR_SAVING_SETTINGS);
}

static void _menuRequestConfig()
{
    WaitSema(menuSemaId);
    if (selected_item->item->current != NULL && itemConfigId != selected_item->item->current->item.id) {
        int resolvedId;
        item_list_t *resolvedSupport;
        const char *startup;

        if (itemConfig) {
            configFree(itemConfig);
            itemConfig = NULL;
        }
        resolvedSupport = selected_item->item->userdata;
        if (!oplResolveGameItem(selected_item->item->current->item.id, resolvedSupport, &resolvedSupport, &resolvedId) || resolvedSupport == NULL) {
            actionStatus = 0;
            SignalSema(menuSemaId);
            return;
        }
        if (itemConfigId == -1 || guiInactiveFrames >= resolvedSupport->delay) {
            itemConfigId = selected_item->item->current->item.id;
            itemConfigSourceId = resolvedId;
            itemConfigSupport = resolvedSupport;
            startup = resolvedSupport->itemGetStartup != NULL ? resolvedSupport->itemGetStartup(resolvedSupport, resolvedId) : NULL;
            if (startup != NULL) {
                strncpy(itemConfigStartup, startup, sizeof(itemConfigStartup) - 1);
                itemConfigStartup[sizeof(itemConfigStartup) - 1] = '\0';
            } else {
                itemConfigStartup[0] = '\0';
            }
            ioPutRequest(IO_CUSTOM_SIMPLEACTION, &_menuLoadConfig);
        }
    } else if (itemConfig)
        actionStatus = 0;

    SignalSema(menuSemaId);
}

config_set_t *menuLoadConfig()
{
    actionStatus = 1;
    itemConfigId = -1;
    itemConfigSourceId = -1;
    itemConfigSupport = NULL;
    itemConfigStartup[0] = '\0';
    guiHandleDeferedIO(&actionStatus, _l(_STR_LOADING_SETTINGS), IO_CUSTOM_SIMPLEACTION, &_menuRequestConfig);
    return itemConfig;
}

// we don't want a pop up when transitioning to or refreshing Game Menu gui.
config_set_t *gameMenuLoadConfig(struct UIItem *ui)
{
    actionStatus = 1;
    itemConfigId = -1;
    itemConfigSourceId = -1;
    itemConfigSupport = NULL;
    itemConfigStartup[0] = '\0';
    guiGameHandleDeferedIO(&actionStatus, ui, IO_CUSTOM_SIMPLEACTION, &_menuRequestConfig);
    if (gPS5Mode)
        ps5GameOptionsLoad(itemConfig);
    return itemConfig;
}

void menuSaveConfig()
{
    actionStatus = 1;
    guiHandleDeferedIO(&actionStatus, _l(_STR_SAVING_SETTINGS), IO_CUSTOM_SIMPLEACTION, &_menuSaveConfig);
}

static void menuInitMainMenu(void)
{
    if (mainMenu)
        submenuDestroy(&mainMenu);

    // initialize the menu
    submenuAppendItem(&mainMenu, -1, NULL, MENU_SETTINGS, _STR_SETTINGS);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_GFX_SETTINGS, _STR_GFX_SETTINGS);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_AUDIO_SETTINGS, _STR_AUDIO_SETTINGS);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_CONTROLLER_SETTINGS, _STR_CONTROLLER_SETTINGS);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_OSD_LANGUAGE_SETTINGS, _STR_OSD_SETTINGS);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_PARENTAL_LOCK, _STR_PARENLOCKCONFIG);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_NET_CONFIG, _STR_NETCONFIG);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_NET_UPDATE, _STR_NET_UPDATE);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_START_NBD, _STR_STARTNBD);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_ABOUT, _STR_ABOUT);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_SAVE_CHANGES, _STR_SAVE_CHANGES);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_EXIT, _STR_EXIT);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_POWER_OFF, _STR_POWEROFF);

    mainMenuCurrent = mainMenu;
}

void menuReinitMainMenu(void)
{
    menuInitMainMenu();
}

void menuInitGameMenu(void)
{
    if (gameMenu)
        submenuDestroy(&gameMenu);

    if (gPS5Mode) {
        submenuAppendItem(&gameMenu, -1, "GSM Video Mode", GAME_PS5_GSM_RESOLUTION, -1);
        submenuAppendItem(&gameMenu, -1, "Virtual Memory Card", GAME_PS5_VMC_MODE, -1);
        submenuAppendItem(&gameMenu, -1, "Cheats (PS2RD)", GAME_PS5_CHEAT_MODE, -1);
#ifdef PADEMU
        submenuAppendItem(&gameMenu, -1, "Wireless Pad (PADEMU)", GAME_PS5_PADEMU_MODE, -1);
#endif
        submenuAppendItem(&gameMenu, -1, (char *)ps5GameCompatNames[0], GAME_PS5_MODE_BASE, -1);
        submenuAppendItem(&gameMenu, -1, (char *)ps5GameCompatNames[1], GAME_PS5_MODE_BASE + 1, -1);
        submenuAppendItem(&gameMenu, -1, (char *)ps5GameCompatNames[2], GAME_PS5_MODE_BASE + 2, -1);
        submenuAppendItem(&gameMenu, -1, (char *)ps5GameCompatNames[3], GAME_PS5_MODE_BASE + 3, -1);
        submenuAppendItem(&gameMenu, -1, (char *)ps5GameCompatNames[4], GAME_PS5_MODE_BASE + 4, -1);
        submenuAppendItem(&gameMenu, -1, (char *)ps5GameCompatNames[5], GAME_PS5_MODE_BASE + 5, -1);
        gameMenuCurrent = gameMenu;
        return;
    }

    // initialize the menu
    submenuAppendItem(&gameMenu, -1, NULL, GAME_COMPAT_SETTINGS, _STR_COMPAT_SETTINGS);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_CHEAT_SETTINGS, _STR_CHEAT_SETTINGS);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_GSM_SETTINGS, _STR_GSCONFIG);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_VMC_SETTINGS, _STR_VMC_SCREEN);
#ifdef PADEMU
    submenuAppendItem(&gameMenu, -1, NULL, GAME_PADEMU_SETTINGS, _STR_PADEMUCONFIG);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_PADMACRO_SETTINGS, _STR_PADMACROCONFIG);
#endif
    submenuAppendItem(&gameMenu, -1, NULL, GAME_OSD_LANGUAGE_SETTINGS, _STR_OSD_SETTINGS);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_SAVE_CHANGES, _STR_SAVE_CHANGES);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_TEST_CHANGES, _STR_TEST);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_REMOVE_CHANGES, _STR_REMOVE_ALL_SETTINGS);
    if (gEnableWrite) {
        submenuAppendItem(&gameMenu, -1, NULL, GAME_RENAME_GAME, _STR_RENAME);
        submenuAppendItem(&gameMenu, -1, NULL, GAME_DELETE_GAME, _STR_DELETE);
    }

    gameMenuCurrent = gameMenu;
}

void menuInitAppMenu(void)
{
    if (appMenu)
        submenuDestroy(&appMenu);

    // initialize the menu
    submenuAppendItem(&appMenu, -1, NULL, 0, _STR_RENAME);
    submenuAppendItem(&appMenu, -1, NULL, 1, _STR_DELETE);

    appMenuCurrent = appMenu;
}

// -------------------------------------------------------------------------------------------
// ---------------------------------------- Menu manipulation --------------------------------
// -------------------------------------------------------------------------------------------
void menuInit()
{
    menu = NULL;
    selected_item = NULL;
    itemConfigId = -1;
    itemConfig = NULL;
    mainMenu = NULL;
    mainMenuCurrent = NULL;
    gameMenu = NULL;
    gameMenuCurrent = NULL;
    appMenu = NULL;
    appMenuCurrent = NULL;
    menuInitMainMenu();

    menuSema.init_count = 1;
    menuSema.max_count = 1;
    menuSema.option = 0;
    menuSemaId = CreateSema(&menuSema);
    if (menuListSemaId < 0) {
        menuListSemaId = sbCreateSemaphore();
    }
}

void menuEnd()
{
    // destroy menu
    menu_list_t *cur = menu;

    while (cur) {
        menu_list_t *td = cur;
        cur = cur->next;

        if (td->item)
            submenuDestroy(&(td->item->submenu));

        menuRemoveHints(td->item);

        free(td);
    }

    submenuDestroy(&mainMenu);
    submenuDestroy(&gameMenu);
    submenuDestroy(&appMenu);

    if (itemConfig) {
        configFree(itemConfig);
        itemConfig = NULL;
    }

    DeleteSema(menuSemaId);
    DeleteSema(menuListSemaId);
    menuListSemaId = -1;
}

static menu_list_t *AllocMenuItem(menu_item_t *item)
{
    menu_list_t *it;

    it = malloc(sizeof(menu_list_t));

    it->prev = NULL;
    it->next = NULL;
    it->item = item;

    return it;
}

void menuAppendItem(menu_item_t *item)
{
    assert(item);

    WaitSema(menuListSemaId);

    if (menu == NULL) {
        menu = AllocMenuItem(item);
        selected_item = menu;
    } else {
        menu_list_t *cur = menu;

        // traverse till the end
        while (cur->next)
            cur = cur->next;

        // create new item
        menu_list_t *newitem = AllocMenuItem(item);

        // link
        cur->next = newitem;
        newitem->prev = cur;
    }

    SignalSema(menuListSemaId);
}

static void refreshMenuPosition(void)
{
    // Find the first menu in the list that is visible and set it as the active menu.
    if (menu == NULL)
        return;

    menu_list_t *cur = menu;
    while (cur->item->visible == 0 && cur->next)
        cur = cur->next;

    if (cur->item->visible == 0) {
        // No visible menu was found, just set the current menu to the first one in the list.
        selected_item = menu;
    } else
        selected_item = cur;
}

void submenuRebuildCache(submenu_list_t *submenu)
{
    while (submenu) {
        if (submenu->item.cache_id)
            free(submenu->item.cache_id);
        if (submenu->item.cache_uid)
            free(submenu->item.cache_uid);

        int size = gTheme->gameCacheCount * sizeof(int);
        submenu->item.cache_id = malloc(size);
        memset(submenu->item.cache_id, -1, size);
        submenu->item.cache_uid = malloc(size);
        memset(submenu->item.cache_uid, -1, size);

        submenu = submenu->next;
    }
}

static submenu_list_t *submenuAllocItem(int icon_id, char *text, int id, int text_id)
{
    submenu_list_t *it = (submenu_list_t *)malloc(sizeof(submenu_list_t));
    char *textCopy = NULL;

    if (text != NULL) {
        textCopy = (char *)malloc(strlen(text) + 1);
        if (textCopy != NULL)
            strcpy(textCopy, text);
    }

    it->prev = NULL;
    it->next = NULL;
    it->item.icon_id = icon_id;
    it->item.text = textCopy;
    it->item.text_id = text_id;
    it->item.id = id;
    it->item.cache_id = NULL;
    it->item.cache_uid = NULL;
    submenuRebuildCache(it);

    return it;
}

submenu_list_t *submenuAppendItem(submenu_list_t **submenu, int icon_id, char *text, int id, int text_id)
{
    if (*submenu == NULL) {
        *submenu = submenuAllocItem(icon_id, text, id, text_id);
        return *submenu;
    }

    submenu_list_t *cur = *submenu;

    // traverse till the end
    while (cur->next)
        cur = cur->next;

    // create new item
    submenu_list_t *newitem = submenuAllocItem(icon_id, text, id, text_id);

    // link
    cur->next = newitem;
    newitem->prev = cur;

    return newitem;
}

static void submenuDestroyItem(submenu_list_t *submenu)
{
    free(submenu->item.cache_id);
    free(submenu->item.cache_uid);
    free(submenu->item.text);

    free(submenu);
}

void submenuRemoveItem(submenu_list_t **submenu, int id)
{
    submenu_list_t *cur = *submenu;
    submenu_list_t *prev = NULL;

    while (cur) {
        if (cur->item.id == id) {
            submenu_list_t *next = cur->next;

            if (prev)
                prev->next = cur->next;

            if (*submenu == cur)
                *submenu = next;

            submenuDestroyItem(cur);

            cur = next;
        } else {
            prev = cur;
            cur = cur->next;
        }
    }
}

void submenuDestroy(submenu_list_t **submenu)
{
    // destroy sub menu
    submenu_list_t *cur = *submenu;

    while (cur) {
        submenu_list_t *td = cur;
        cur = cur->next;

        submenuDestroyItem(td);
    }

    *submenu = NULL;
}

void menuAddHint(menu_item_t *menu, int text_id, int icon_id)
{
    // allocate a new hint item
    menu_hint_item_t *hint = malloc(sizeof(menu_hint_item_t));

    hint->text_id = text_id;
    hint->icon_id = icon_id;
    hint->next = NULL;

    if (menu->hints) {
        menu_hint_item_t *top = menu->hints;

        // rewind to end
        for (; top->next; top = top->next)
            ;

        top->next = hint;
    } else {
        menu->hints = hint;
    }
}

void menuRemoveHints(menu_item_t *menu)
{
    while (menu->hints) {
        menu_hint_item_t *hint = menu->hints;
        menu->hints = hint->next;
        free(hint);
    }
}

char *menuItemGetText(menu_item_t *it)
{
    if (it->text_id >= 0)
        return _l(it->text_id);
    else
        return it->text;
}

char *submenuItemGetText(submenu_item_t *it)
{
    if (it->text_id >= 0)
        return _l(it->text_id);
    else
        return it->text;
}

static void swap(submenu_list_t *a, submenu_list_t *b)
{
    submenu_list_t *pa, *nb;
    pa = a->prev;
    nb = b->next;

    a->next = nb;
    b->prev = pa;
    b->next = a;
    a->prev = b;

    if (pa)
        pa->next = b;

    if (nb)
        nb->prev = a;
}

// Sorts the given submenu by comparing the on-screen titles
void submenuSort(submenu_list_t **submenu)
{
    // a simple bubblesort
    // *submenu = mergeSort(*submenu);
    submenu_list_t *head;
    int sorted = 0;

    if ((submenu == NULL) || (*submenu == NULL) || ((*submenu)->next == NULL))
        return;

    head = *submenu;

    while (!sorted) {
        sorted = 1;

        submenu_list_t *tip = head;

        while (tip->next) {
            submenu_list_t *nxt = tip->next;

            char *txt1 = submenuItemGetText(&tip->item);
            char *txt2 = submenuItemGetText(&nxt->item);

            int cmp = strcasecmp(txt1, txt2);

            if (cmp > 0) {
                swap(tip, nxt);

                if (tip == head)
                    head = nxt;

                sorted = 0;
            } else {
                tip = tip->next;
            }
        }
    }

    *submenu = head;
}

static int ps5MenuTitleMatchesAlpha(const char *title)
{
    extern int gPS5AlphaIdx;
    char firstChar;

    if (gPS5AlphaIdx <= 0)
        return 1;
    if (title == NULL || title[0] == '\0')
        return 0;

    firstChar = title[0];
    if (firstChar >= 'a' && firstChar <= 'z')
        firstChar -= 32;

    return firstChar >= 'A' && firstChar <= 'Z' && (firstChar - 'A' + 1) == gPS5AlphaIdx;
}

static int ps5MenuGameIsVisible(submenu_list_t *entry)
{
    item_list_t *support;
    int sourceId;
    opl_io_module_t *owner;
    int encodedItem;

    if (selected_item == NULL || selected_item->item == NULL || entry == NULL)
        return 0;

    support = (item_list_t *)selected_item->item->userdata;
    if (!oplResolveGameItem(entry->item.id, support, &support, &sourceId))
        return 0;

    if (support == NULL || !support->enabled || sourceId < 0)
        return 0;

    owner = (opl_io_module_t *)support->owner;
    if (owner == NULL)
        return 0;

    encodedItem = oplIsGameItemIdEncoded(entry->item.id);
    if (!encodedItem && owner->menuItem.visible == 0)
        return 0;

    if (support->itemGetCount != NULL && sourceId >= support->itemGetCount(support))
        return 0;

    return ps5MenuTitleMatchesAlpha(submenuItemGetText(&entry->item));
}

static submenu_list_t *ps5MenuFindVisibleGameByIndex(int targetIndex)
{
    submenu_list_t *cur;
    int index = 0;

    if (selected_item == NULL || selected_item->item == NULL || targetIndex < 0)
        return NULL;

    cur = selected_item->item->submenu;
    while (cur != NULL) {
        if (ps5MenuGameIsVisible(cur)) {
            if (index == targetIndex)
                return cur;
            index++;
        }
        cur = cur->next;
    }

    return NULL;
}

static submenu_list_t *ps5MenuGetActionGame(void)
{
    submenu_list_t *cur;

    if (selected_item == NULL || selected_item->item == NULL)
        return NULL;

    if (ps5MenuGameIsVisible(selected_item->item->current))
        return selected_item->item->current;

    cur = selected_item->item->submenu;
    while (cur != NULL) {
        if (ps5MenuGameIsVisible(cur)) {
            selected_item->item->current = cur;
            selected_item->item->pagestart = cur;
            return cur;
        }
        cur = cur->next;
    }

    return NULL;
}

static void ps5MenuMoveGame(int direction)
{
    submenu_list_t *cur;
    submenu_list_t *target;
    int visibleCount = 0;
    int currentIndex = -1;
    int targetIndex;
    int index = 0;

    if (selected_item == NULL || selected_item->item == NULL || selected_item->item->submenu == NULL)
        return;

    cur = selected_item->item->submenu;
    while (cur != NULL) {
        if (ps5MenuGameIsVisible(cur)) {
            if (cur == selected_item->item->current)
                currentIndex = index;
            visibleCount++;
            index++;
        }
        cur = cur->next;
    }

    if (visibleCount <= 0)
        return;

    if (currentIndex < 0) {
        targetIndex = direction > 0 ? 0 : visibleCount - 1;
    } else {
        targetIndex = currentIndex + (direction > 0 ? 1 : -1);
        if (targetIndex >= visibleCount)
            targetIndex = 0;
        else if (targetIndex < 0)
            targetIndex = visibleCount - 1;
    }

    target = ps5MenuFindVisibleGameByIndex(targetIndex);
    if (target == NULL || target == selected_item->item->current)
        return;

    selected_item->item->current = target;
    selected_item->item->pagestart = target;
    gPS5CarouselNavInterrupt = 4;
    sfxPlay(SFX_CURSOR);
}

static void menuNextH()
{
    struct menu_list *next = selected_item->next;
    while (next != NULL && next->item->visible == 0)
        next = next->next;

    // If we found a valid menu transition to it.
    if (next != NULL) {
        selected_item = next;
        itemConfigId = -1;
        sfxPlay(SFX_CURSOR);
    }
}

static void menuPrevH()
{
    struct menu_list *prev = selected_item->prev;
    while (prev != NULL && prev->item->visible == 0)
        prev = prev->prev;

    if (prev != NULL) {
        selected_item = prev;
        itemConfigId = -1;
        sfxPlay(SFX_CURSOR);
    }
}

static void menuFirstPage()
{
    submenu_list_t *cur = selected_item->item->current;
    if (cur) {
        if (cur->prev) {
            sfxPlay(SFX_CURSOR);
        }

        selected_item->item->current = selected_item->item->submenu;
        selected_item->item->pagestart = selected_item->item->current;
    }
}

static void menuLastPage()
{
    submenu_list_t *cur = selected_item->item->current;
    if (cur) {
        if (cur->next) {
            sfxPlay(SFX_CURSOR);
        }
        while (cur->next)
            cur = cur->next; // go to end

        selected_item->item->current = cur;

        int itms = ((items_list_t *)gTheme->itemsList->extended)->displayedItems;
        while (--itms && cur->prev) // and move back to have a full page
            cur = cur->prev;

        selected_item->item->pagestart = cur;
    }
}

static void menuNextV()
{
    submenu_list_t *cur = selected_item->item->current;

    if (cur && cur->next) {
        selected_item->item->current = cur->next;
        sfxPlay(SFX_CURSOR);

        // if the current item is beyond the page start, move the page start one page down
        cur = selected_item->item->pagestart;
        int itms = ((items_list_t *)gTheme->itemsList->extended)->displayedItems + 1;
        while (--itms && cur)
            if (selected_item->item->current == cur)
                return;
            else
                cur = cur->next;

        selected_item->item->pagestart = selected_item->item->current;
    } else { // wrap to start
        menuFirstPage();
    }
}

static void menuPrevV()
{
    submenu_list_t *cur = selected_item->item->current;

    if (cur && cur->prev) {
        selected_item->item->current = cur->prev;
        sfxPlay(SFX_CURSOR);

        // if the current item is on the page start, move the page start one page up
        if (selected_item->item->pagestart == cur) {
            int itms = ((items_list_t *)gTheme->itemsList->extended)->displayedItems + 1; // +1 because the selection will move as well
            while (--itms && selected_item->item->pagestart->prev)
                selected_item->item->pagestart = selected_item->item->pagestart->prev;
        }
    } else { // wrap to end
        menuLastPage();
    }
}

static void menuNextPage()
{
    submenu_list_t *cur = selected_item->item->pagestart;

    if (cur && cur->next) {
        int itms = ((items_list_t *)gTheme->itemsList->extended)->displayedItems + 1;
        sfxPlay(SFX_CURSOR);

        while (--itms && cur->next)
            cur = cur->next;

        selected_item->item->current = cur;
        selected_item->item->pagestart = selected_item->item->current;
    } else { // wrap to start
        menuFirstPage();
    }
}

static void menuPrevPage()
{
    submenu_list_t *cur = selected_item->item->pagestart;

    if (cur && cur->prev) {
        int itms = ((items_list_t *)gTheme->itemsList->extended)->displayedItems + 1;
        sfxPlay(SFX_CURSOR);

        while (--itms && cur->prev)
            cur = cur->prev;

        selected_item->item->current = cur;
        selected_item->item->pagestart = selected_item->item->current;
    } else { // wrap to end
        menuLastPage();
    }
}

void menuSetSelectedItem(menu_item_t *item)
{
    menu_list_t *itm = menu;

    while (itm) {
        if (itm->item == item) {
            selected_item = itm;
            return;
        }

        itm = itm->next;
    }
}

void menuRenderMenu()
{
    if (gPS5Mode) {
        int scrW, scrH;
        int count = 0;
        int sitem = 0;
        int cp = 0;
        int listTop = 76;
        int listBottom = 402;
        int rowY = 104;
        int rowStep = 34;
        int focusY;
        int scrollOffset = 0;
        int footerY;
        int semiBoldFont = thmGetPS5SemiBoldFont();
        int regFont = thmGetPS5RegFont();
        int headerFont = thmGetPS5HeaderFont();
        int smallFont = thmGetPS5SmallFont();
        submenu_list_t *it;

        rmGetScreenExtents(&scrW, &scrH);
        footerY = scrH - 47;

        thmDrawAeroBackground();

        // Top Frosted Aero Header
        thmDrawAeroGlassPanel(34, 22, scrW - 68, 44, 14,
                              GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x6E),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x38);
        fntRenderString(headerFont, 54, 44, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "Advanced Settings",
                        AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));
        fntRenderString(smallFont, scrW - 54, 44, ALIGN_RIGHT | ALIGN_VCENTER, 0, 0, "PS2 Loader",
                        AERO_FONT_RGBA(0x0E, 0x62, 0x9C, 0x80));

        // Main Frosted Aero Panel
        thmDrawAeroGlassPanel(34, listTop, scrW - 68, listBottom - listTop, 16,
                              GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x6A),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x30);

        if (mainMenu) {
            if (!mainMenuCurrent)
                mainMenuCurrent = mainMenu;

            for (it = mainMenu; it; count++, it = it->next) {
                if (it == mainMenuCurrent)
                    sitem = count;
            }

            focusY = rowY + sitem * rowStep;
            if (focusY > listBottom - 30)
                scrollOffset = focusY - (listBottom - 30);
            else if (focusY < listTop + 28)
                scrollOffset = focusY - (listTop + 28);
            rowY -= scrollOffset;

            for (it = mainMenu; it; it = it->next, cp++) {
                int y = rowY + cp * rowStep;
                int focused = (cp == sitem);
                if (y >= listTop + 18 && y <= listBottom - 18) {
                    if (focused)
                        thmDrawAeroPill(52, y - 15, scrW - 104, 30, 1);
                    fntRenderString(focused ? semiBoldFont : regFont, scrW / 2, y, ALIGN_CENTER | ALIGN_VCENTER, 0, 0,
                                    submenuItemGetText(&it->item),
                                    focused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
                }
            }
        }

        // Bottom Frosted Aero Footer
        thmDrawAeroGlassPanel(34, scrH - 66, scrW - 68, 38, 14,
                              GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x6E),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x34);
        thmDrawAeroIconAndText(gSelectButton == KEY_CIRCLE ? CIRCLE_ICON : CROSS_ICON, "Open", semiBoldFont, 54, footerY,
                               AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
        thmDrawAeroRightIconAndText(gSelectButton == KEY_CIRCLE ? CROSS_ICON : CIRCLE_ICON, "Back", semiBoldFont, scrW - 54, footerY,
                                    AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
        return;
    }

    guiDrawBGPlasma();

    if (!mainMenu)
        return;

    // draw the animated menu
    if (!mainMenuCurrent)
        mainMenuCurrent = mainMenu;

    submenu_list_t *it = mainMenu;

    // calculate the number of items
    int count = 0;
    int sitem = 0;
    for (; it; count++, it = it->next) {
        if (it == mainMenuCurrent)
            sitem = count;
    }

    int spacing = 25;
    int y = (gTheme->usedHeight >> 1) - (spacing * (count >> 1));
    int cp = 0; // current position
    for (it = mainMenu; it; it = it->next, cp++) {
        // render, advance
        fntRenderString(gTheme->fonts[0], 320, y, ALIGN_CENTER, 0, 0, submenuItemGetText(&it->item), (cp == sitem) ? gTheme->selTextColor : gTheme->textColor);
        y += spacing;
        if (cp == (MENU_ABOUT - 1))
            y += spacing / 2;
    }

    // hints
    guiDrawSubMenuHints();
}

int menuSetParentalLockCheckState(int enabled)
{
    int wasEnabled;

    wasEnabled = parentalLockCheckEnabled;
    parentalLockCheckEnabled = enabled ? 1 : 0;

    return wasEnabled;
}

int menuCheckParentalLock(void)
{
    const char *parentalLockPassword;
    char password[CONFIG_KEY_VALUE_LEN];
    int result;

    result = 0; // Default to unlocked.
    if (parentalLockCheckEnabled) {
        config_set_t *configOPL = configGetByType(CONFIG_OPL);

        // Prompt for password, only if one was set.
        if (configGetStr(configOPL, CONFIG_OPL_PARENTAL_LOCK_PWD, &parentalLockPassword) && (parentalLockPassword[0] != '\0')) {
            password[0] = '\0';
            if (diaShowKeyb(password, CONFIG_KEY_VALUE_LEN, 1, _l(_STR_PARENLOCK_ENTER_PASSWORD_TITLE))) {
                if (strncmp(parentalLockPassword, password, CONFIG_KEY_VALUE_LEN) == 0) {
                    result = 0;
                    parentalLockCheckEnabled = 0; // Stop asking for the password.
                } else if (strncmp(OPL_PARENTAL_LOCK_MASTER_PASS, password, CONFIG_KEY_VALUE_LEN) == 0) {
                    guiMsgBox(_l(_STR_PARENLOCK_DISABLE_WARNING), 0, NULL);

                    configRemoveKey(configOPL, CONFIG_OPL_PARENTAL_LOCK_PWD);
                    saveConfig(CONFIG_OPL, 1);

                    result = 0;
                    parentalLockCheckEnabled = 0; // Stop asking for the password.
                } else {
                    guiMsgBox(_l(_STR_PARENLOCK_PASSWORD_INCORRECT), 0, NULL);
                    result = EACCES;
                }
            } else // User aborted.
                result = EACCES;
        }
    }

    return result;
}

int gPS5SavedVMode = -1;
int gPS5SavedUISound = -1;
int gPS5TempUISound = 1;
int gPS5SavedShowCoverImages = -1;
int gPS5TempShowCoverImages = 1;
int gPS5SavedShowGamesLogo = -1;
int gPS5TempShowGamesLogo = 1;
int gPS5SavedSortMode = -1;
int gPS5TempSortMode = 1;
int gPS5SavedSelectButton = -1;
int gPS5TempSelectButton = KEY_CIRCLE;
int gPS5SavedControllerType = -1;
int gPS5TempControllerType = 0;
int gPS5ControllerLogVisible = 0;
int gPS5ControllerLogStep = 0;
int gPS5ControllerLogCaptured = 0;
int gPS5ControllerLogNavTestEnabled = 0;
unsigned int gPS5ControllerLogBridgePadData = 0;
int gPS5XboxNavEnabled = 0;
unsigned int gPS5XboxNavPadData = 0;
int gPS5XboxControllerConnected = 0;
int gPS5PadLoopReady = 0;
int gPS5AdvSettingsSel = 0;
#define PS5_ADV_SETTINGS_COUNT 14

volatile int gPS5FilesBusy = 0;
int gPS5FilesScanned = 0;
int gPS5FilesSelected = 0;
int gPS5FilesItemCount = 0;
char gPS5FilesCurrentPath[PS5_FILES_PATH_MAX] = "";
ps5_file_item_t gPS5Files[PS5_FILES_MAX_ITEMS];
char gPS5FilesClipPath[PS5_FILES_PATH_MAX] = "";
char gPS5FilesClipName[PS5_FILES_NAME_MAX] = "";
int gPS5FilesClipIsDir = 0;
int gPS5FilesClipMode = 0; // 0 = empty, 1 = copy, 2 = cut
int gPS5FilesActionMenuOpen = 0;
int gPS5FilesActionSel = 0;
int gPS5FilesConfirmOpen = 0;
int gPS5FilesConfirmFocus = 0;
char gPS5FilesOpMessage[128] = "";
int gPS5FilesOpPercent = 0;
char gPS5FilesToast[96] = "";
unsigned int gPS5FilesToastFrame = 0;
static volatile int gPS5FilesScanQueued = 0;
static char gPS5FilesPendingDeletePath[PS5_FILES_PATH_MAX] = "";
static int gPS5FilesPendingDeleteIsDir = 0;
char gPS5ControllerLogDevice[96] = "DEVICE: not detected";
char gPS5ControllerLogLatest[192] = "Latest: no report";
char gPS5ControllerLogPressed[128] = "Pressed: no input found";
char gPS5ControllerLogBridge[128] = "Bridge: no valid input packet";
char gPS5ControllerLogRaw[160] = "Raw: no input";
char gPS5ControllerLogDs2[160] = "DS2: no data";
char gPS5ControllerLogStatus[96] = "Cross: capture  Square: save  Triangle: nav test  Circle: close";
char gPS5ControllerLogLines[20][192];
int gPS5SmbSettingsSel = 0;
int gPS5TempEthEnabled = 0;
int gPS5TempSmbAddressType = 0;
int gPS5TempSmbDhcp = 1;
int gPS5TempSmbPort = 445;
int gPS5TempSmbCache = 16;
char gPS5TempSmbIp[16] = "192.168.1.10";
char gPS5TempSmbName[17] = "";
char gPS5TempSmbShare[32] = "";
char gPS5TempSmbUser[32] = "";
char gPS5TempSmbPassword[32] = "";
char gPS5TempSmbPrefix[32] = "";
static volatile int gPS5SmbPromptState = 0; // 0 = can ask, 1 = answered, 2 = loading
static volatile int gPS5SmbLoadStatus = 0;
static volatile int gPS5SmbRefreshQueued = 0;
static int gPS5SmbHadGamesBeforeLoad = 0;
static unsigned int gPS5SmbAutoStartFrame = 0;
static unsigned int gPS5SmbManualRefreshFrame = 0;
static unsigned int gPS5SmbRetryFrame = 0;
volatile int gPS5SmbUiLoading = 0;

volatile int gPS5AppsLoading = 0;
int gPS5AppsScanned = 0;
int gPS5AppsSelected = 0;
int gPS5AppsItemCount = 0;
int gPS5AppsGroupCount = 0;
ps5_app_item_t gPS5Apps[PS5_APPS_MAX_ITEMS];
ps5_app_group_t gPS5AppGroups[PS5_APPS_MAX_GROUPS];
static volatile int gPS5AppsScanQueued = 0;

static void ps5CheckSmbConnectionTask(void);
int gPS5SmbDialogState = 0; // 0 = hidden, 1 = confirm, 2 = loading, 3 = info, 4 = error
int gPS5SmbDialogFocus = 1; // 1 = Yes, 0 = No
char gPS5SmbDialogMessage[128] = "";

int gPS5SmbCheckDialogState = 0; // 0 = hidden, 1 = testing, 2 = success, 3 = error
char gPS5SmbCheckDialogMessage[256] = "";

static void ps5LoadSmbGamesTask(void);
extern int bdmIsDeviceLoading(void);

static const char *ps5ControllerLogSteps[] = {
    "IDLE",
    "DPAD_UP",
    "DPAD_DOWN",
    "DPAD_LEFT",
    "DPAD_RIGHT",
    "A_OR_CROSS",
    "B_OR_CIRCLE",
    "X_OR_SQUARE",
    "Y_OR_TRIANGLE",
    "LB_L1",
    "RB_R1",
    "LT_L2",
    "RT_R2",
    "VIEW_SELECT",
    "MENU_START",
    "L3",
    "R3",
    "LEFT_STICK_MOVE",
    "RIGHT_STICK_MOVE",
    NULL};

#define XBOXUSB_BIND_RPC_ID 0x18E38791
#define XBOXUSB_GET_RAW     1
#define XBOXUSB_GET_DATA    2

static SifRpcClientData_t gXboxUsbRpc;
static u8 gXboxUsbRpcReady = 0;
// Pad RPC DMA buffers to exact 64-byte EE cache-line multiples to prevent cache-line invalidation corrupting adjacent BSS!
static u8 gXboxUsbRpcBuf[128] __attribute__((aligned(64)));
static u8 gXboxUsbDataRpcBuf[64] __attribute__((aligned(64)));

static int gXboxUsbBindCooldown = 0;

static int ps5BindXboxUsbRpc(void)
{
#ifdef PADEMU
    int retries;

    if (gXboxUsbRpcReady)
        return 1;

    if (gXboxUsbBindCooldown > 0) {
        gXboxUsbBindCooldown--;
        return 0;
    }

    memset(&gXboxUsbRpc, 0, sizeof(gXboxUsbRpc));
    for (retries = 0; retries < 4; retries++) {
        if (SifBindRpc(&gXboxUsbRpc, XBOXUSB_BIND_RPC_ID, 0) >= 0 && gXboxUsbRpc.server != NULL) {
            gXboxUsbRpcReady = 1;
            return 1;
        }
        nopdelay();
    }
    gXboxUsbBindCooldown = 60;
#endif

    return 0;
}

static int ps5GetXboxUsbRawReport(u8 *raw)
{
#ifdef PADEMU
    if (!ps5BindXboxUsbRpc())
        return 0;

    memset(gXboxUsbRpcBuf, 0, sizeof(gXboxUsbRpcBuf));
    if (SifCallRpc(&gXboxUsbRpc, XBOXUSB_GET_RAW, 0, gXboxUsbRpcBuf, 1, gXboxUsbRpcBuf, 72, NULL, NULL) != 0)
        return 0;

    memcpy(raw, gXboxUsbRpcBuf, 72);
    return 1;
#else
    return 0;
#endif
}

static int ps5GetXboxUsbDs2Report(u8 *ds2)
{
#ifdef PADEMU
    if (!ps5BindXboxUsbRpc())
        return 0;

    memset(gXboxUsbDataRpcBuf, 0, sizeof(gXboxUsbDataRpcBuf));
    if (SifCallRpc(&gXboxUsbRpc, XBOXUSB_GET_DATA, 0, gXboxUsbDataRpcBuf, 1, gXboxUsbDataRpcBuf, 18, NULL, NULL) != 0)
        return 0;

    memcpy(ds2, gXboxUsbDataRpcBuf, 18);
    return 1;
#else
    return 0;
#endif
}

static int ps5AppsNameEndsWithElf(const char *name)
{
    int len;

    if (name == NULL)
        return 0;

    len = strlen(name);
    if (len < 4)
        return 0;

    name += len - 4;
    return name[0] == '.' &&
           (name[1] == 'e' || name[1] == 'E') &&
           (name[2] == 'l' || name[2] == 'L') &&
           (name[3] == 'f' || name[3] == 'F');
}

static const char *ps5AppsBaseName(const char *path)
{
    const char *base = path;
    const char *p;

    if (path == NULL)
        return "";

    for (p = path; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ':')
            base = p + 1;
    }

    return base;
}

static void ps5AppsJoinPath(char *dst, int dstSize, const char *dir, const char *name)
{
    int len;
    int isSmb;

    if (dstSize <= 0)
        return;

    len = strlen(dir);
    isSmb = (strncasecmp(dir, "smb", 3) == 0);
    if (isSmb) {
        if (len > 0 && (dir[len - 1] == '\\' || dir[len - 1] == '/' || dir[len - 1] == ':'))
            snprintf(dst, dstSize, "%s%s", dir, name);
        else
            snprintf(dst, dstSize, "%s\\%s", dir, name);
    } else if (len > 0 && (dir[len - 1] == '/' || dir[len - 1] == '\\' || (dir[len - 1] == ':' && strncmp(dir, "pfs", 3) == 0))) {
        snprintf(dst, dstSize, "%s%s", dir, name);
    } else {
        snprintf(dst, dstSize, "%s/%s", dir, name);
    }
}

static int ps5AppsFindOrAddGroup(const char *title)
{
    int i;

    for (i = 0; i < gPS5AppsGroupCount; i++) {
        if (strcmp(gPS5AppGroups[i].title, title) == 0)
            return i;
    }

    if (gPS5AppsGroupCount >= PS5_APPS_MAX_GROUPS)
        return -1;

    i = gPS5AppsGroupCount++;
    memset(&gPS5AppGroups[i], 0, sizeof(gPS5AppGroups[i]));
    strncpy(gPS5AppGroups[i].title, title, sizeof(gPS5AppGroups[i].title) - 1);
    return i;
}

static int ps5AppsHasPath(const char *path)
{
    int i;
    if (path == NULL)
        return 0;
    for (i = 0; i < gPS5AppsItemCount; i++) {
        if (strcasecmp(gPS5Apps[i].path, path) == 0)
            return 1;
    }
    return 0;
}

static void ps5AppsAddItemWithTitle(int group, const char *path, const char *customName)
{
    ps5_app_item_t *app;

    if (group < 0 || gPS5AppsItemCount >= PS5_APPS_MAX_ITEMS || path == NULL || path[0] == '\0')
        return;

    if (ps5AppsHasPath(path))
        return;

    app = &gPS5Apps[gPS5AppsItemCount++];
    memset(app, 0, sizeof(*app));
    strncpy(app->path, path, sizeof(app->path) - 1);
    if (customName != NULL && customName[0] != '\0')
        strncpy(app->name, customName, sizeof(app->name) - 1);
    else
        strncpy(app->name, ps5AppsBaseName(path), sizeof(app->name) - 1);
    app->group = group;
    gPS5AppGroups[group].count++;
}

static void ps5AppsAddItem(int group, const char *path)
{
    ps5AppsAddItemWithTitle(group, path, NULL);
}

static int ps5AppsShouldSkipDir(const char *name)
{
    static const char *skipList[] = {
        "DVD", "CD", "ART", "VMC", "CFG", "CHT", "THM", "LNG", "LOGO", "POPS",
        "System Volume Information", "$RECYCLE.BIN", "RECYCLER", "FOUND.000", NULL
    };
    int i;
    if (name == NULL || name[0] == '\0')
        return 1;
    for (i = 0; skipList[i] != NULL; i++) {
        if (strcasecmp(name, skipList[i]) == 0)
            return 1;
    }
    return 0;
}

static void ps5AppsScanDirectory(const char *dirPath, int group, int depth)
{
    DIR *dir;
    struct dirent *entry;

    if (dirPath == NULL || depth > PS5_APPS_SCAN_MAX_DEPTH || gPS5AppsItemCount >= PS5_APPS_MAX_ITEMS)
        return;

    dir = opendir(dirPath);
    if (dir == NULL)
        return;

    while ((entry = readdir(dir)) != NULL && gPS5AppsItemCount < PS5_APPS_MAX_ITEMS) {
        char path[PS5_APPS_PATH_MAX];
        int isDir = 0;

        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;

        ps5AppsJoinPath(path, sizeof(path), dirPath, entry->d_name);

        if (entry->d_type == DT_DIR) {
            isDir = 1;
        } else if (ps5AppsNameEndsWithElf(entry->d_name)) {
            ps5AppsAddItem(group, path);
            continue;
        } else if (entry->d_type != DT_REG) {
            // PS2 FAT32/exFAT (mass), PFS (pfs0), and SMB drivers often return DT_UNKNOWN
            struct stat st;
            if (stat(path, &st) == 0 && S_ISDIR(st.st_mode))
                isDir = 1;
        }

        if (isDir) {
            if (!ps5AppsShouldSkipDir(entry->d_name))
                ps5AppsScanDirectory(path, group, depth + 1);
        }
    }

    closedir(dir);
}

static int ps5AppsScanRoot(const char *title, const char *root)
{
    DIR *dir;
    int group;
    char altRoot[64];
    const char *scanPath = root;

    if (root == NULL || root[0] == '\0')
        return 0;

    dir = opendir(scanPath);
    if (dir == NULL) {
        int len = strlen(root);
        if (len > 1 && len < (int)sizeof(altRoot) - 2) {
            if (root[len - 1] == '/') {
                strncpy(altRoot, root, len - 1);
                altRoot[len - 1] = '\0';
            } else {
                snprintf(altRoot, sizeof(altRoot), "%s/", root);
            }
            dir = opendir(altRoot);
            if (dir != NULL)
                scanPath = altRoot;
        }
    }

    if (dir == NULL)
        return 0;
    closedir(dir);

    group = ps5AppsFindOrAddGroup(title);
    if (group >= 0)
        ps5AppsScanDirectory(scanPath, group, 0);
    return 1;
}

static const char *ps5AppsBdmDeviceLabel(item_list_t *support);

static const char *ps5AppsGroupLabelForPath(const char *path)
{
    if (path == NULL)
        return "Apps";
    if (strncasecmp(path, "mc0:", 4) == 0)
        return "Memory Card 1";
    if (strncasecmp(path, "mc1:", 4) == 0)
        return "Memory Card 2";
    if (strncasecmp(path, "pfs", 3) == 0 || strncasecmp(path, "hdd", 3) == 0)
        return "Internal HDD";
    if (strncasecmp(path, "smb", 3) == 0)
        return "SMB Network";
    if (strncasecmp(path, "mass", 4) == 0) {
        int idx = path[4] - '0';
        if (idx >= 0 && idx < MAX_BDM_DEVICES) {
            item_list_t *support = bdmGetDeviceObject(idx);
            if (support != NULL && support->enabled)
                return ps5AppsBdmDeviceLabel(support);
        }
        return "USB";
    }
    return "Apps";
}

static void ps5AppsParseConfApps(const char *cfgPath)
{
    int fd;
    char buf[4096];
    int bytes;
    char *line;

    if (cfgPath == NULL || gPS5AppsItemCount >= PS5_APPS_MAX_ITEMS)
        return;

    fd = open(cfgPath, O_RDONLY);
    if (fd < 0)
        return;

    bytes = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (bytes <= 0)
        return;
    buf[bytes] = '\0';

    line = buf;
    while (line && *line && gPS5AppsItemCount < PS5_APPS_MAX_ITEMS) {
        char *next = strchr(line, '\n');
        char *eq;
        if (next)
            *next++ = '\0';

        // Strip trailing CR/spaces
        {
            int l = strlen(line);
            while (l > 0 && (line[l - 1] == '\r' || line[l - 1] == ' ' || line[l - 1] == '\t'))
                line[--l] = '\0';
        }

        eq = strchr(line, '=');
        if (eq && eq != line) {
            char *title = line;
            char *path = eq + 1;
            *eq = '\0';
            while (*path == ' ' || *path == '\t')
                path++;
            if (ps5AppsNameEndsWithElf(path)) {
                int group = ps5AppsFindOrAddGroup(ps5AppsGroupLabelForPath(path));
                if (group >= 0)
                    ps5AppsAddItemWithTitle(group, path, title);
            }
        }
        line = next;
    }
}

static const char *ps5AppsBdmDeviceLabel(item_list_t *support)
{
    bdm_device_data_t *bdmData;

    if (support == NULL || support->priv == NULL)
        return "USB";

    bdmData = (bdm_device_data_t *)support->priv;
    switch (bdmData->bdmDeviceType) {
        case BDM_TYPE_SDC:
            return "MX4SIO";
        case BDM_TYPE_ATA:
            return "HDD (exFAT/FAT32)";
        case BDM_TYPE_ILINK:
            return "iLink";
        case BDM_TYPE_USB:
        default:
            return "USB";
    }
}

static void ps5AppsScanTask(void)
{
    int i;
    item_list_t *eth;

    gPS5AppsLoading = 1;
    gPS5AppsScanned = 1;
    gPS5AppsItemCount = 0;
    gPS5AppsGroupCount = 0;
    gPS5AppsSelected = 0;
    memset(gPS5Apps, 0, sizeof(gPS5Apps));
    memset(gPS5AppGroups, 0, sizeof(gPS5AppGroups));

    ps5AppsScanRoot("Memory Card 1", "mc0:/");
    ps5AppsScanRoot("Memory Card 2", "mc1:/");

    for (i = 0; i < MAX_BDM_DEVICES; i++) {
        item_list_t *support = bdmGetDeviceObject(i);
        char root[16];
        char label[32];

        snprintf(root, sizeof(root), "mass%d:", i);
        if (support != NULL && support->enabled) {
            snprintf(label, sizeof(label), "%s", ps5AppsBdmDeviceLabel(support));
        } else {
            if (i == 0)
                snprintf(label, sizeof(label), "USB");
            else
                snprintf(label, sizeof(label), "USB %d", i + 1);
        }
        ps5AppsScanRoot(label, root);
    }

    ps5AppsScanRoot("Internal HDD", "pfs0:");
    if (gHDDPrefix != NULL && gHDDPrefix[0] != '\0' && strcmp(gHDDPrefix, "pfs0:") != 0)
        ps5AppsScanRoot("Internal HDD", gHDDPrefix);

    eth = ethGetObject(0);
    if (eth != NULL && eth->enabled && gNetworkStartup == 0) {
        char *ethPfx = eth->itemGetPrefix ? eth->itemGetPrefix(eth) : "smb0:";
        if (ethPfx != NULL && ethPfx[0] != '\0')
            ps5AppsScanRoot("SMB Network", ethPfx);
        if (ethPfx == NULL || strcasecmp(ethPfx, "smb0:") != 0)
            ps5AppsScanRoot("SMB Network", "smb0:");
    }

    // Also load any custom entries from classic OPL conf_apps.cfg files
    ps5AppsParseConfApps("mc0:/OPL/conf_apps.cfg");
    ps5AppsParseConfApps("mc1:/OPL/conf_apps.cfg");
    ps5AppsParseConfApps("mc0:/PS2L/conf_apps.cfg");
    ps5AppsParseConfApps("mc1:/PS2L/conf_apps.cfg");
    ps5AppsParseConfApps("mass0:/conf_apps.cfg");
    ps5AppsParseConfApps("mass0:/APPS/conf_apps.cfg");
    ps5AppsParseConfApps("pfs0:conf_apps.cfg");
    if (eth != NULL && eth->enabled && gNetworkStartup == 0)
        ps5AppsParseConfApps("smb0:conf_apps.cfg");

    if (gPS5AppsSelected >= gPS5AppsItemCount)
        gPS5AppsSelected = gPS5AppsItemCount > 0 ? gPS5AppsItemCount - 1 : 0;

    gPS5AppsLoading = 0;
    gPS5AppsScanQueued = 0;
}

void ps5QueueAppsScan(int force)
{
    if (gPS5AppsLoading || gPS5AppsScanQueued)
        return;

    if (!force && gPS5AppsScanned)
        return;

    gPS5AppsScanQueued = 1;
    gPS5AppsLoading = 1;
    if (ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5AppsScanTask) < 0) {
        gPS5AppsLoading = 0;
        gPS5AppsScanQueued = 0;
    }
}

void ps5LaunchSelectedApp(void)
{
    if (gPS5AppsLoading || gPS5AppsItemCount <= 0 || gPS5AppsSelected < 0 || gPS5AppsSelected >= gPS5AppsItemCount)
        return;

    ps5DrawAppLaunchTransition();
    sysExecElf(gPS5Apps[gPS5AppsSelected].path);
}

static void ps5FormatControllerBytes(char *dst, int dstSize, const u8 *data, int len)
{
    int i;
    int pos = 0;

    dst[0] = '\0';
    if (len > 64)
        len = 64;

    for (i = 0; i < len && pos < dstSize - 4; i++)
        pos += snprintf(dst + pos, dstSize - pos, "%02X%s", data[i], i == len - 1 ? "" : " ");
}

static int ps5ReadControllerRaw(u8 *raw)
{
    if (ps5GetXboxUsbRawReport(raw)) {
        unsigned int vid = raw[0] | (raw[1] << 8);
        unsigned int pid = raw[2] | (raw[3] << 8);
        unsigned int status = raw[4];
        unsigned int reportLen = raw[5];
        unsigned int ep = raw[6];
        unsigned int packet = raw[7];
        char bytes[170];

        ps5FormatControllerBytes(bytes, sizeof(bytes), raw + 8, reportLen ? reportLen : 64);

        if (vid || pid)
            snprintf(gPS5ControllerLogDevice, sizeof(gPS5ControllerLogDevice), "DEVICE VID=%04X PID=%04X STATUS=%02X EP_IN=%02X PACKET=%u REPORT_LEN=%u", vid, pid, status, ep, packet, reportLen);
        else
            snprintf(gPS5ControllerLogDevice, sizeof(gPS5ControllerLogDevice), "DEVICE: not detected");

        snprintf(gPS5ControllerLogLatest, sizeof(gPS5ControllerLogLatest), "Latest: %s", bytes[0] ? bytes : "no report");
        return vid || pid || reportLen;
    }
    memset(raw, 0, 72);
    snprintf(gPS5ControllerLogDevice, sizeof(gPS5ControllerLogDevice), "DEVICE: Xbox USB logger not ready");
    snprintf(gPS5ControllerLogLatest, sizeof(gPS5ControllerLogLatest), "Latest: no report");
    return 0;
}

static void ps5AppendPressed(char *dst, int dstSize, int *first, const char *name)
{
    int len = strlen(dst);

    if (len >= dstSize - 2)
        return;

    snprintf(dst + len, dstSize - len, "%s%s", *first ? "" : " + ", name);
    *first = 0;
}

static unsigned int ps5Ds2ReportToPadData(const u8 *ds2)
{
    u16 rawBtns = ds2[0] | (ds2[1] << 8);
    unsigned int padData = (unsigned int)(0xFFFF ^ rawBtns);
    u8 lx = ds2[4];
    u8 ly = ds2[5];

    if (lx < 64)
        padData |= PAD_LEFT;
    else if (lx > 192)
        padData |= PAD_RIGHT;
    if (ly < 64)
        padData |= PAD_UP;
    else if (ly > 192)
        padData |= PAD_DOWN;

    return padData;
}

static void ps5UpdateControllerBridgeStatus(const u8 *data)
{
    u8 ds2[18];
    unsigned int padData = 0;
    int isXInput360 = (data[0] == 0x00 && data[1] == 0x14);
    int isXInput360W = ((data[0] & 0x08) == 0 && data[1] == 0x01);
    int isXboxOne = (data[0] == 0x20);

    if (!isXboxOne && !isXInput360 && !isXInput360W) {
        gPS5ControllerLogBridgePadData = 0;
        if (!gPS5ControllerLogVisible)
            gPS5XboxNavPadData = 0;
        snprintf(gPS5ControllerLogBridge, sizeof(gPS5ControllerLogBridge), "Bridge: waiting for XInput/Xbox packet");
        return;
    }

    if (ps5GetXboxUsbDs2Report(ds2)) {
        padData = ps5Ds2ReportToPadData(ds2);
    } else if (isXInput360 || isXInput360W) {
        const u8 *p = isXInput360W ? (data + 4) : data;
        int lx = (short)((p[7] << 8) | p[6]);
        int ly = (short)((p[9] << 8) | p[8]);
        if (p[2] & 0x01) padData |= PAD_UP;
        if (p[2] & 0x02) padData |= PAD_DOWN;
        if (p[2] & 0x04) padData |= PAD_LEFT;
        if (p[2] & 0x08) padData |= PAD_RIGHT;
        if (p[2] & 0x10) padData |= PAD_START;
        if (p[2] & 0x20) padData |= PAD_SELECT;
        if (p[2] & 0x40) padData |= PAD_L3;
        if (p[2] & 0x80) padData |= PAD_R3;
        if (p[3] & 0x01) padData |= PAD_L1;
        if (p[3] & 0x02) padData |= PAD_R1;
        if (p[3] & 0x10) padData |= PAD_CROSS;
        if (p[3] & 0x20) padData |= PAD_CIRCLE;
        if (p[3] & 0x40) padData |= PAD_SQUARE;
        if (p[3] & 0x80) padData |= PAD_TRIANGLE;
        if (p[4] > 20) padData |= PAD_L2;
        if (p[5] > 20) padData |= PAD_R2;
        if (lx < -10000) padData |= PAD_LEFT;
        else if (lx > 10000) padData |= PAD_RIGHT;
        if (ly > 10000) padData |= PAD_UP;
        else if (ly < -10000) padData |= PAD_DOWN;
    } else {
        u16 lt = data[6] | (data[7] << 8);
        u16 rt = data[8] | (data[9] << 8);
        int lx = (short)((data[11] << 8) | data[10]);
        int ly = (short)((data[13] << 8) | data[12]);
        if (data[5] & 0x01) padData |= PAD_UP;
        if (data[5] & 0x02) padData |= PAD_DOWN;
        if (data[5] & 0x04) padData |= PAD_LEFT;
        if (data[5] & 0x08) padData |= PAD_RIGHT;
        if (data[5] & 0x10) padData |= PAD_L1;
        if (data[5] & 0x20) padData |= PAD_R1;
        if (data[5] & 0x40) padData |= PAD_L3;
        if (data[5] & 0x80) padData |= PAD_R3;
        if (data[4] & 0x04) padData |= PAD_START;
        if (data[4] & 0x08) padData |= PAD_SELECT;
        if (data[4] & 0x10) padData |= PAD_CROSS;
        if (data[4] & 0x20) padData |= PAD_CIRCLE;
        if (data[4] & 0x40) padData |= PAD_SQUARE;
        if (data[4] & 0x80) padData |= PAD_TRIANGLE;
        if (lt > 0) padData |= PAD_L2;
        if (rt > 0) padData |= PAD_R2;
        if (lx < -10000) padData |= PAD_LEFT;
        else if (lx > 10000) padData |= PAD_RIGHT;
        if (ly > 10000) padData |= PAD_UP;
        else if (ly < -10000) padData |= PAD_DOWN;
    }

    gPS5ControllerLogBridgePadData = padData;
    if (!gPS5ControllerLogVisible)
        gPS5XboxNavPadData = padData;
    if (padData)
        snprintf(gPS5ControllerLogBridge, sizeof(gPS5ControllerLogBridge), "Bridge: %s paddata=0x%04X%s",
                 isXInput360W ? "XInput360W" : (isXInput360 ? "XInput360" : "XboxOne"),
                 padData & 0xFFFF, gPS5ControllerLogNavTestEnabled ? " (nav on)" : "");
    else
        snprintf(gPS5ControllerLogBridge, sizeof(gPS5ControllerLogBridge), "Bridge: %s ready, neutral%s",
                 isXInput360W ? "XInput360W" : (isXInput360 ? "XInput360" : "XboxOne"),
                 gPS5ControllerLogNavTestEnabled ? " (nav on)" : "");
}

static void ps5UpdateControllerLiveStatus(void)
{
    u8 raw[72];
    u8 ds2[18];
    u8 *data;
    int first = 1;
    int hasSignal = 0;
    u16 lt, rt;
    int lx, ly, rx, ry;
    int isXInput360, isXInput360W, isXboxOne;

    if (!ps5ReadControllerRaw(raw)) {
        gPS5ControllerLogBridgePadData = 0;
        if (!gPS5ControllerLogVisible)
            gPS5XboxNavPadData = 0;
        snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: no input found");
        snprintf(gPS5ControllerLogBridge, sizeof(gPS5ControllerLogBridge), "Bridge: no raw report");
        snprintf(gPS5ControllerLogRaw, sizeof(gPS5ControllerLogRaw), "Raw: no input");
        snprintf(gPS5ControllerLogDs2, sizeof(gPS5ControllerLogDs2), "DS2: no data");
        return;
    }

    data = raw + 8;
    ps5UpdateControllerBridgeStatus(data);
    isXInput360 = (data[0] == 0x00 && data[1] == 0x14);
    isXInput360W = ((data[0] & 0x08) == 0 && data[1] == 0x01);
    isXboxOne = (data[0] == 0x20);

    if (!isXboxOne && !isXInput360 && !isXInput360W) {
        if (data[0] || data[1] || data[2] || data[3])
            snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: non-input packet b0-b9=%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",
                     data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7], data[8], data[9]);
        else
            snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: no input found");
        snprintf(gPS5ControllerLogRaw, sizeof(gPS5ControllerLogRaw), "Raw: packet b0-b9=%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",
                 data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7], data[8], data[9]);
        snprintf(gPS5ControllerLogDs2, sizeof(gPS5ControllerLogDs2), "DS2: waiting for input packet");
        return;
    }

    snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: ");

    if (isXInput360 || isXInput360W) {
        const u8 *p = isXInput360W ? (data + 4) : data;
        if (p[2] & 0x01) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Up");
        if (p[2] & 0x02) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Down");
        if (p[2] & 0x04) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Left");
        if (p[2] & 0x08) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Right");
        if (p[2] & 0x10) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Start");
        if (p[2] & 0x20) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Select/Back");
        if (p[2] & 0x40) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L3");
        if (p[2] & 0x80) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R3");
        if (p[3] & 0x01) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L1/LB");
        if (p[3] & 0x02) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R1/RB");
        if (p[3] & 0x10) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Cross/A");
        if (p[3] & 0x20) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Circle/B");
        if (p[3] & 0x40) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Square/X");
        if (p[3] & 0x80) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Triangle/Y");
        lt = p[4];
        rt = p[5];
        if (lt > 20) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L2/LT");
        if (rt > 20) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R2/RT");
        lx = (short)((p[7] << 8) | p[6]);
        ly = (short)((p[9] << 8) | p[8]);
        rx = (short)((p[11] << 8) | p[10]);
        ry = (short)((p[13] << 8) | p[12]);
        snprintf(gPS5ControllerLogRaw, sizeof(gPS5ControllerLogRaw), "Raw(XInput): b2=%02X b3=%02X LT=%u RT=%u LX=%d LY=%d RX=%d RY=%d",
                 p[2], p[3], lt, rt, lx, ly, rx, ry);
    } else {
        if (data[5] & 0x01) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Up");
        if (data[5] & 0x02) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Down");
        if (data[5] & 0x04) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Left");
        if (data[5] & 0x08) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Right");
        if (data[5] & 0x10) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L1/LB");
        if (data[5] & 0x20) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R1/RB");
        if (data[5] & 0x40) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L3");
        if (data[5] & 0x80) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R3");
        if (data[4] & 0x04) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Start/Menu");
        if (data[4] & 0x08) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Select/View");
        if (data[4] & 0x10) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Cross/A");
        if (data[4] & 0x20) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Circle/B");
        if (data[4] & 0x40) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Square/X");
        if (data[4] & 0x80) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Triangle/Y");
        lt = data[6] | (data[7] << 8);
        rt = data[8] | (data[9] << 8);
        if (lt > 0) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L2/LT");
        if (rt > 0) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R2/RT");
        lx = (short)((data[11] << 8) | data[10]);
        ly = (short)((data[13] << 8) | data[12]);
        rx = (short)((data[15] << 8) | data[14]);
        ry = (short)((data[17] << 8) | data[16]);
        snprintf(gPS5ControllerLogRaw, sizeof(gPS5ControllerLogRaw), "Raw: b4=%02X b5=%02X LT=%u RT=%u LX=%d LY=%d RX=%d RY=%d",
                 data[4], data[5], lt, rt, lx, ly, rx, ry);
    }

    if (ps5GetXboxUsbDs2Report(ds2)) {
        u16 buttons = ds2[0] | (ds2[1] << 8);
        snprintf(gPS5ControllerLogDs2, sizeof(gPS5ControllerLogDs2), "DS2: btn=%04X LX=%u LY=%u RX=%u RY=%u L2=%u R2=%u",
                 buttons, ds2[4], ds2[5], ds2[2], ds2[3], ds2[16], ds2[17]);
    } else {
        snprintf(gPS5ControllerLogDs2, sizeof(gPS5ControllerLogDs2), "DS2: data not ready");
    }
    if (lx < -10000 || lx > 10000 || ly < -10000 || ly > 10000)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Left Stick");
    if (rx < -10000 || rx > 10000 || ry < -10000 || ry > 10000)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Right Stick");

    if (first) {
        hasSignal = (gPS5ControllerLogBridgePadData != 0);
        if (hasSignal)
            snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: signal b0-b9=%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",
                     data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7], data[8], data[9]);
        else
            snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: no input found");
    }
}

void ps5PollXboxNavigation(void)
{
    u8 raw[72];
    u8 ds2[18];
    int connected = 0;

    if (gPS5ControllerLogVisible)
        return;

    if (!ps5GetXboxUsbRawReport(raw)) {
        gPS5XboxControllerConnected = 0;
        gPS5XboxNavEnabled = 0;
        gPS5XboxNavPadData = 0;
        return;
    }

    connected = (raw[0] != 0 || raw[1] != 0 || raw[2] != 0 || raw[3] != 0 || (raw[4] & 0x04) != 0);
    gPS5XboxControllerConnected = connected;
    gPS5XboxNavEnabled = connected || (gPS5TempControllerType == 3 || guiGameGetPadEmuGlobalController() == 3);

    if (!connected) {
        gPS5XboxNavPadData = 0;
        return;
    }

    // Use IOP-translated DS2 report directly (works for Xbox One, XInput/360, and 360 Wireless)
    if (ps5GetXboxUsbDs2Report(ds2)) {
        gPS5XboxNavPadData = ps5Ds2ReportToPadData(ds2);
    } else {
        ps5UpdateControllerBridgeStatus(raw + 8);
    }
}

static void ps5FilesSetToast(const char *msg)
{
    extern int guiFrameId;
    if (msg == NULL)
        return;
    strncpy(gPS5FilesToast, msg, sizeof(gPS5FilesToast) - 1);
    gPS5FilesToast[sizeof(gPS5FilesToast) - 1] = '\0';
    gPS5FilesToastFrame = guiFrameId;
}

static void ps5FilesJoinPath(char *dst, int dstSize, const char *dir, const char *name)
{
    int len;
    int isSmb;
    if (dstSize <= 0)
        return;
    len = strlen(dir);
    isSmb = (strncasecmp(dir, "smb", 3) == 0);
    if (isSmb) {
        if (len > 0 && (dir[len - 1] == '\\' || dir[len - 1] == '/' || dir[len - 1] == ':'))
            snprintf(dst, dstSize, "%s%s", dir, name);
        else
            snprintf(dst, dstSize, "%s\\%s", dir, name);
    } else if (len > 0 && (dir[len - 1] == '/' || dir[len - 1] == '\\' || (dir[len - 1] == ':' && strncmp(dir, "pfs", 3) == 0))) {
        snprintf(dst, dstSize, "%s%s", dir, name);
    } else {
        snprintf(dst, dstSize, "%s/%s", dir, name);
    }
}

static int ps5FilesTryOpenDir(const char *root, char *resolvedPath, int resolvedSize)
{
    DIR *dir = opendir(root);
    if (dir != NULL) {
        closedir(dir);
        if (resolvedPath != NULL) {
            strncpy(resolvedPath, root, resolvedSize - 1);
            resolvedPath[resolvedSize - 1] = '\0';
        }
        return 1;
    }
    int len = strlen(root);
    if (len > 1 && len < resolvedSize - 2) {
        char alt[PS5_FILES_PATH_MAX];
        if (root[len - 1] == '/') {
            strncpy(alt, root, len - 1);
            alt[len - 1] = '\0';
        } else {
            snprintf(alt, sizeof(alt), "%s/", root);
        }
        dir = opendir(alt);
        if (dir != NULL) {
            closedir(dir);
            if (resolvedPath != NULL) {
                strncpy(resolvedPath, alt, resolvedSize - 1);
                resolvedPath[resolvedSize - 1] = '\0';
            }
            return 1;
        }
    }
    return 0;
}

static void ps5FilesAddDevice(const char *label, const char *root)
{
    char resolved[PS5_FILES_PATH_MAX];
    ps5_file_item_t *it;

    if (gPS5FilesItemCount >= PS5_FILES_MAX_ITEMS)
        return;
    if (!ps5FilesTryOpenDir(root, resolved, sizeof(resolved)))
        return;

    it = &gPS5Files[gPS5FilesItemCount++];
    memset(it, 0, sizeof(*it));
    strncpy(it->name, label, sizeof(it->name) - 1);
    strncpy(it->path, resolved, sizeof(it->path) - 1);
    it->isDir = 1;
    it->isParent = 0;
    it->isDevice = 1;
    it->size = 0;
}

static void ps5FilesSortRange(int startIdx, int count)
{
    int i, j;
    for (i = startIdx; i < count - 1; i++) {
        for (j = i + 1; j < count; j++) {
            int swapIt = 0;
            if (gPS5Files[i].isDir != gPS5Files[j].isDir) {
                if (!gPS5Files[i].isDir && gPS5Files[j].isDir)
                    swapIt = 1;
            } else if (strcasecmp(gPS5Files[i].name, gPS5Files[j].name) > 0) {
                swapIt = 1;
            }
            if (swapIt) {
                ps5_file_item_t tmp = gPS5Files[i];
                gPS5Files[i] = gPS5Files[j];
                gPS5Files[j] = tmp;
            }
        }
    }
}

static void ps5FilesScanTask(void)
{
    int i;

    gPS5FilesBusy = 1;
    gPS5FilesScanned = 1;
    gPS5FilesOpPercent = 0;
    snprintf(gPS5FilesOpMessage, sizeof(gPS5FilesOpMessage), "Reading folder...");
    gPS5FilesItemCount = 0;
    memset(gPS5Files, 0, sizeof(gPS5Files));

    if (gPS5FilesCurrentPath[0] == '\0') {
        item_list_t *eth;
        ps5FilesAddDevice("Memory Card 1  (mc0:)", "mc0:/");
        ps5FilesAddDevice("Memory Card 2  (mc1:)", "mc1:/");

        for (i = 0; i < MAX_BDM_DEVICES; i++) {
            item_list_t *support = bdmGetDeviceObject(i);
            char root[16];
            char label[64];
            snprintf(root, sizeof(root), "mass%d:", i);
            if (support != NULL && support->enabled)
                snprintf(label, sizeof(label), "%s  (mass%d:)", ps5AppsBdmDeviceLabel(support), i);
            else
                snprintf(label, sizeof(label), "USB %d  (mass%d:)", i + 1, i);
            ps5FilesAddDevice(label, root);
        }

        ps5FilesAddDevice("Internal HDD  (pfs0:)", "pfs0:");

        eth = ethGetObject(0);
        if (eth != NULL && eth->enabled && gNetworkStartup == 0) {
            ps5FilesAddDevice("SMB Network  (smb0:)", "smb0:");
        }
    } else {
        char openPath[PS5_FILES_PATH_MAX];
        DIR *dir = NULL;
        struct dirent *entry;

        // Always add ".." parent entry at index 0
        {
            ps5_file_item_t *parent = &gPS5Files[gPS5FilesItemCount++];
            memset(parent, 0, sizeof(*parent));
            strncpy(parent->name, "..", sizeof(parent->name) - 1);
            strncpy(parent->path, "..", sizeof(parent->path) - 1);
            parent->isDir = 1;
            parent->isParent = 1;
            parent->isDevice = 0;
        }

        if (ps5FilesTryOpenDir(gPS5FilesCurrentPath, openPath, sizeof(openPath))) {
            dir = opendir(openPath);
        }

        if (dir != NULL) {
            while ((entry = readdir(dir)) != NULL && gPS5FilesItemCount < PS5_FILES_MAX_ITEMS) {
                char fullPath[PS5_FILES_PATH_MAX];
                struct stat st;
                int isDir = 0;
                unsigned long long fileSize = 0;
                ps5_file_item_t *it;

                if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
                    continue;

                ps5FilesJoinPath(fullPath, sizeof(fullPath), openPath, entry->d_name);

                if (entry->d_type == DT_DIR) {
                    isDir = 1;
                } else {
                    if (stat(fullPath, &st) == 0) {
                        if (S_ISDIR(st.st_mode))
                            isDir = 1;
                        else
                            fileSize = (unsigned long long)st.st_size;
                    }
                }

                it = &gPS5Files[gPS5FilesItemCount++];
                memset(it, 0, sizeof(*it));
                strncpy(it->name, entry->d_name, sizeof(it->name) - 1);
                strncpy(it->path, fullPath, sizeof(it->path) - 1);
                it->isDir = isDir;
                it->isParent = 0;
                it->isDevice = 0;
                it->size = fileSize;
            }
            closedir(dir);
            if (gPS5FilesItemCount > 2)
                ps5FilesSortRange(1, gPS5FilesItemCount);
        }
    }

    if (gPS5FilesSelected >= gPS5FilesItemCount)
        gPS5FilesSelected = gPS5FilesItemCount > 0 ? gPS5FilesItemCount - 1 : 0;
    if (gPS5FilesSelected < 0)
        gPS5FilesSelected = 0;

    gPS5FilesOpMessage[0] = '\0';
    gPS5FilesOpPercent = 0;
    gPS5FilesBusy = 0;
    gPS5FilesScanQueued = 0;
}

void ps5QueueFilesScan(int force)
{
    if (gPS5FilesBusy || gPS5FilesScanQueued)
        return;
    if (!force && gPS5FilesScanned)
        return;

    gPS5FilesScanQueued = 1;
    gPS5FilesBusy = 1;
    if (ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5FilesScanTask) < 0) {
        gPS5FilesBusy = 0;
        gPS5FilesScanQueued = 0;
    }
}

static void ps5FilesGoUp(void)
{
    char *colon;
    char *lastSlash;
    char *lastBack;
    int len;

    if (gPS5FilesCurrentPath[0] == '\0')
        return;

    len = strlen(gPS5FilesCurrentPath);
    while (len > 0 && (gPS5FilesCurrentPath[len - 1] == '/' || gPS5FilesCurrentPath[len - 1] == '\\')) {
        if (len >= 2 && gPS5FilesCurrentPath[len - 2] == ':')
            break;
        gPS5FilesCurrentPath[--len] = '\0';
    }

    colon = strchr(gPS5FilesCurrentPath, ':');
    if (colon == NULL) {
        gPS5FilesCurrentPath[0] = '\0';
    } else if (colon[1] == '\0' || ((colon[1] == '/' || colon[1] == '\\') && colon[2] == '\0')) {
        gPS5FilesCurrentPath[0] = '\0';
    } else {
        lastSlash = strrchr(gPS5FilesCurrentPath, '/');
        lastBack = strrchr(gPS5FilesCurrentPath, '\\');
        if (lastBack > lastSlash)
            lastSlash = lastBack;
        if (lastSlash != NULL && lastSlash > colon + 1) {
            *lastSlash = '\0';
        } else if (lastSlash == colon + 1) {
            colon[2] = '\0';
        } else {
            colon[1] = '\0';
        }
    }

    gPS5FilesSelected = 0;
    ps5QueueFilesScan(1);
}

// =========================================================================
// BUILT-IN PS2 HOMEBREW STORE (Plain HTTP via PS2HomebrewStore.com -> SMB)
// =========================================================================
#define PS5_STORE_HOST          "downloads.ps2homebrewstore.com"
#define PS5_STORE_FALLBACK_IP1  "104.21.33.146"
#define PS5_STORE_FALLBACK_IP2  "172.67.146.105"
#define PS5_STORE_PORT          80
#define PS5_STORE_USER_AGENT    "OPL/1.2.0"
#define PS5_STORE_CHUNK_SIZE    16384

static const ps5_store_entry_t gPS5StoreCatalog[PS5_STORE_CATALOG_COUNT] = {
    {"Apollo Save Tool",        "APP",  "Manage, decrypt & patch PS2 saves",         "APP_APOLLO",        "/SAS/APP_APOLLO.psu",                   1575},
    {"wLaunchELF R3Z",          "APP",  "Classic PS2 file manager & ELF launcher",   "APP_WLE-R3Z",       "/SAS/APP_WLE-R3Z.psu",                   541},
    {"GSM HDTV Selector",       "APP",  "Force 480p / 720p / 1080i video modes",     "APP_GSM",           "/SAS/APP_GSM.psu",                       170},
    {"SMS Media Player",        "APP",  "Play AVI & MP3 media from USB or SMB",      "APP_SMS",           "/SAS/APP_SMS.psu",                       964},
    {"NHDDL (Neutrino)",        "APP",  "Fast Neutrino ISO game launcher",           "APP_NHDDL",         "/SAS/APP_NHDDL.psu",                     522},
    {"OPL 1.2.0 Beta",          "APP",  "Open PS2 Loader latest beta build",         "APP_OPL120B",       "/SAS/APP_OPL/APP_OPL120B2257.psu",      1500},
    {"Memory Card Annihilator", "APP",  "Format & test PS1/PS2 memory cards",        "DST_MCA",           "/SAS/DST_MCA.psu",                       714},
    {"ESR Launcher",            "APP",  "Boot ESR-patched DVD-R backup discs",       "APP_ESR-LAUNCHER",  "/SAS/APP_ESR-LAUNCHER.psu",             1115},
    {"PS2Link",                 "APP",  "Network ELF loader for PC dev tools",       "DBG_PS2LINK",       "/SAS/DBG_PS2LINK.psu",                   153},
    {"PicoDrive 2.05",          "EMU",  "Sega Genesis / Mega Drive emulator",        "EMU_PICODRIVE205",  "/SAS/EMU_PICODRIVE/EMU_PICODRIVE205.psu",1208},
    {"DKWDRV (PS1)",            "EMU",  "PlayStation 1 disc & USB driver",           "PS1_DKWDRV",        "/SAS/PS1_DKWDRV.psu",                    922},
    {"Super Mario 64 PS2",      "GAME", "Native PlayStation 2 port of SM64",         "GME_SM64",          "/SAS/GME_SM64.psu",                     6863},
    {"Hermes",                  "GAME", "Retro 2D platformer homebrew game",         "GME_HERMES",        "/SAS/GME_HERMES.psu",                   2757},
    {"OSDMenu",                 "SYS",  "Custom PS2 OSDSYS menu launcher",           "SYS_OSDMENU",       "/SAS/SYS_OSDMENU.psu",                   442},
    {"PowerOff",                "SYS",  "Instant PS2 console power off utility",     "SYS_POWEROFF",      "/SAS/SYS_POWEROFF.psu",                  109},
    {"Reboot",                  "SYS",  "Instant PS2 console restart utility",       "SYS_RESTART",       "/SAS/SYS_RESTART.psu",                   122},
};

int gPS5StoreOpen = 0;
int gPS5StoreSelected = 0;
volatile int gPS5StoreBusy = 0;
volatile int gPS5StoreCancel = 0;
int gPS5StoreState = 0;
int gPS5StoreProgress = 0;
char gPS5StoreStatusMsg[128] = "";
unsigned char gPS5StoreInstalled[PS5_STORE_CATALOG_COUNT];
char gPS5AppsToast[96] = "";
unsigned int gPS5AppsToastFrame = 0;
static int gPS5StoreDownloadIdx = -1;
static int gPS5StoreInstalledDirty = 0;

static void ps5AppsSetToast(const char *msg)
{
    extern int guiFrameId;
    if (msg == NULL)
        return;
    strncpy(gPS5AppsToast, msg, sizeof(gPS5AppsToast) - 1);
    gPS5AppsToast[sizeof(gPS5AppsToast) - 1] = '\0';
    gPS5AppsToastFrame = guiFrameId;
}

const ps5_store_entry_t *ps5StoreGetCatalog(int *outCount)
{
    if (outCount != NULL)
        *outCount = PS5_STORE_CATALOG_COUNT;
    return gPS5StoreCatalog;
}

int ps5StoreIsSmbReady(void)
{
    item_list_t *eth = ethGetObject(0);
    return (eth != NULL && eth->enabled && gNetworkStartup == 0);
}

static void ps5StoreBuildSmbAppsRoot(char *out, int outSize)
{
    item_list_t *eth = ethGetObject(0);
    const char *pfx = (eth != NULL && eth->itemGetPrefix != NULL) ? eth->itemGetPrefix(eth) : "smb0:";
    char clean[64];
    int len;

    if (pfx == NULL || pfx[0] == '\0')
        pfx = "smb0:";

    strncpy(clean, pfx, sizeof(clean) - 1);
    clean[sizeof(clean) - 1] = '\0';
    len = strlen(clean);
    while (len > 0 && (clean[len - 1] == '/' || clean[len - 1] == '\\'))
        clean[--len] = '\0';

    if (len > 0 && clean[len - 1] == ':')
        snprintf(out, outSize, "%sAPPS", clean);
    else
        snprintf(out, outSize, "%s\\APPS", clean);
}

static void ps5StoreCheckInstalledTask(void)
{
    char appsRoot[128];
    int i;

    if (!ps5StoreIsSmbReady()) {
        memset(gPS5StoreInstalled, 0, sizeof(gPS5StoreInstalled));
        return;
    }

    ps5StoreBuildSmbAppsRoot(appsRoot, sizeof(appsRoot));
    for (i = 0; i < PS5_STORE_CATALOG_COUNT; i++) {
        char dirPath[192];
        DIR *d;
        snprintf(dirPath, sizeof(dirPath), "%s\\%s", appsRoot, gPS5StoreCatalog[i].folder);
        d = opendir(dirPath);
        if (d != NULL) {
            closedir(d);
            gPS5StoreInstalled[i] = 1;
        } else {
            gPS5StoreInstalled[i] = 0;
        }
    }
}

static int ps5StoreWriteAll(int fd, const char *buf, int len)
{
    int written = 0;
    while (written < len) {
        int r = write(fd, buf + written, len - written);
        if (r <= 0)
            return -1;
        written += r;
    }
    return 0;
}

static s32 ps5StoreConnect(int *hostIdx)
{
    static char *hosts[3] = {PS5_STORE_HOST, PS5_STORE_FALLBACK_IP1, PS5_STORE_FALLBACK_IP2};
    int start = (hostIdx != NULL && *hostIdx >= 0 && *hostIdx < 3) ? *hostIdx : 0;
    int tries;

    for (tries = 0; tries < 3; tries++) {
        int idx = (start + tries) % 3;
        s32 sock = HttpEstabConnection(hosts[idx], PS5_STORE_PORT);
        if (sock >= 0) {
            if (hostIdx != NULL)
                *hostIdx = idx;
            return sock;
        }
    }
    return -1;
}

static int ps5StoreExtractPsuToSmb(const char *psuPath, const char *destDir, char *ioBuf, int ioBufSize)
{
    int inFd;
    unsigned char hdr[512];
    int extractedFiles = 0;
    long fileTotalSize;

    inFd = open(psuPath, O_RDONLY);
    if (inFd < 0)
        return -1;

    fileTotalSize = lseek(inFd, 0, SEEK_END);
    lseek(inFd, 0, SEEK_SET);
    if (fileTotalSize < 1024) {
        close(inFd);
        return -2;
    }

    mkdir(destDir, 0777);

    while (!gPS5StoreCancel) {
        int r = read(inFd, hdr, 512);
        unsigned int mode;
        unsigned int size;
        char entryName[36];
        int n;

        if (r < 512)
            break;

        mode = (unsigned int)hdr[0] | ((unsigned int)hdr[1] << 8);
        size = (unsigned int)hdr[4] | ((unsigned int)hdr[5] << 8) | ((unsigned int)hdr[6] << 16) | ((unsigned int)hdr[7] << 24);

        memset(entryName, 0, sizeof(entryName));
        for (n = 0; n < 32 && hdr[64 + n] != 0; n++) {
            char c = (char)hdr[64 + n];
            if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
                c = '_';
            entryName[n] = c;
        }

        // Directory header (mode bit 0x0020): skip root dir, ".", ".."
        if (mode & 0x0020)
            continue;

        if (size > 32 * 1024 * 1024)
            break;

        // Regular file entry: stream out to destDir\entryName
        if (entryName[0] != '\0' && strcmp(entryName, ".") != 0 && strcmp(entryName, "..") != 0) {
            char outPath[256];
            int outFd;
            unsigned int rem = size;

            snprintf(outPath, sizeof(outPath), "%s\\%s", destDir, entryName);
            outFd = open(outPath, O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (outFd >= 0) {
                while (rem > 0 && !gPS5StoreCancel) {
                    int want = rem > (unsigned int)ioBufSize ? ioBufSize : (int)rem;
                    int got = read(inFd, ioBuf, want);
                    if (got <= 0)
                        break;
                    if (ps5StoreWriteAll(outFd, ioBuf, got) < 0) {
                        close(outFd);
                        close(inFd);
                        return -3;
                    }
                    rem -= (unsigned int)got;
                }
                close(outFd);
                if (rem == 0)
                    extractedFiles++;
            } else {
                // Skip unreadable/unwritable entry payload safely
                lseek(inFd, (off_t)size, SEEK_CUR);
            }
        } else {
            lseek(inFd, (off_t)size, SEEK_CUR);
        }

        // PSU file payload is padded to 1024-byte blocks
        {
            unsigned int pad = (1024 - (size % 1024)) % 1024;
            if (pad > 0)
                lseek(inFd, (off_t)pad, SEEK_CUR);
        }

        if (fileTotalSize > 0) {
            long pos = lseek(inFd, 0, SEEK_CUR);
            int pct = 85 + (int)((pos * 15L) / fileTotalSize);
            if (pct > 99) pct = 99;
            gPS5StoreProgress = pct;
        }
    }

    close(inFd);
    return extractedFiles > 0 ? 0 : -4;
}

static void ps5StoreDownloadTask(void)
{
    int idx = gPS5StoreDownloadIdx;
    const ps5_store_entry_t *item;
    char appsRoot[128];
    char tmpPsuPath[192];
    char destDir[192];
    char *buf = NULL;
    int fd = -1;
    s32 sock = -1;
    int hostIdx = 0;
    u32 offset = 0;
    u32 expectedBytes;
    int err = 0;

    if (idx < 0 || idx >= PS5_STORE_CATALOG_COUNT || !ps5StoreIsSmbReady()) {
        snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "SMB not connected.");
        gPS5StoreState = 3;
        gPS5StoreBusy = 0;
        return;
    }

    item = &gPS5StoreCatalog[idx];
    expectedBytes = item->sizeKb * 1024U;
    if (expectedBytes < 65536U)
        expectedBytes = 65536U;

    ps5StoreBuildSmbAppsRoot(appsRoot, sizeof(appsRoot));
    mkdir(appsRoot, 0777);
    snprintf(tmpPsuPath, sizeof(tmpPsuPath), "%s\\_store_tmp.psu", appsRoot);
    snprintf(destDir, sizeof(destDir), "%s\\%s", appsRoot, item->folder);

    buf = (char *)memalign(64, PS5_STORE_CHUNK_SIZE);
    if (buf == NULL) {
        snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Out of memory.");
        gPS5StoreState = 3;
        gPS5StoreBusy = 0;
        return;
    }

    fd = open(tmpPsuPath, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) {
        free(buf);
        snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Cannot write to SMB APPS folder (check write permission).");
        gPS5StoreState = 3;
        gPS5StoreBusy = 0;
        return;
    }

    snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Connecting to PS2HomebrewStore...");
    gPS5StoreProgress = 2;

    while (!gPS5StoreCancel && offset < 16U * 1024U * 1024U) {
        s8 connMode = HTTP_CMODE_PERSISTENT;
        u16 length = PS5_STORE_CHUNK_SIZE;
        int res;
        int statusCode;
        int retry;

        res = -1;
        statusCode = 0;
        for (retry = 0; retry < 3 && !gPS5StoreCancel; retry++) {
            if (sock < 0) {
                sock = ps5StoreConnect(&hostIdx);
                if (sock < 0) {
                    DelayThread(250000);
                    continue;
                }
            }
            connMode = HTTP_CMODE_PERSISTENT;
            length = PS5_STORE_CHUNK_SIZE;
            res = HttpSendGetRequestRange(sock, PS5_STORE_USER_AGENT, PS5_STORE_HOST, &connMode,
                                          item->uri, offset, offset + PS5_STORE_CHUNK_SIZE - 1, buf, &length);
            statusCode = HttpGetLastStatusCode();
            if (connMode == HTTP_CMODE_CLOSED || res < 0) {
                HttpCloseConnection(sock);
                sock = -1;
            }
            if (res == 206 || res == 200 || res == 416 || statusCode == 404 || statusCode == 403 || (res == -EPIPE && length > 0))
                break;
            // Try next host on connection failure
            hostIdx = (hostIdx + 1) % 3;
            DelayThread(200000);
        }

        if (gPS5StoreCancel) {
            err = -10;
            break;
        }

        if (res == -EPIPE && length > 0)
            res = 206;

        if (res == 416 && offset > 0) {
            err = 0;
            break;
        }

        if (statusCode == 404 || statusCode == 403) {
            err = -20;
            snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Server returned HTTP %d.", statusCode);
            break;
        }

        if (!((res == 206 || (res == 200 && offset == 0)) && length > 0)) {
            err = -30;
            snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Network error (HTTP %d / rc %d). Check internet & gateway.", statusCode, res);
            break;
        }

        if (ps5StoreWriteAll(fd, buf, length) < 0) {
            err = -40;
            snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "SMB write failed. Check share permissions.");
            break;
        }

        offset += length;
        {
            int pct = (int)(((unsigned long long)offset * 84ULL) / (unsigned long long)expectedBytes);
            if (pct > 84) pct = 84;
            if (pct < 3) pct = 3;
            gPS5StoreProgress = pct;
            snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Downloading %s (%lu / %u KB)...",
                     item->name, (unsigned long)(offset / 1024U), item->sizeKb);
        }

        if (res == 200 || length < PS5_STORE_CHUNK_SIZE)
            break;
    }

    if (sock >= 0) {
        HttpCloseConnection(sock);
        sock = -1;
    }
    close(fd);

    if (gPS5StoreCancel) {
        remove(tmpPsuPath);
        free(buf);
        snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Download cancelled.");
        gPS5StoreState = 3;
        gPS5StoreBusy = 0;
        return;
    }

    if (err == 0 && offset >= 1024) {
        snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Extracting to %s...", destDir);
        gPS5StoreProgress = 86;
        if (ps5StoreExtractPsuToSmb(tmpPsuPath, destDir, buf, PS5_STORE_CHUNK_SIZE) == 0) {
            gPS5StoreInstalled[idx] = 1;
            gPS5StoreInstalledDirty = 1;
            gPS5StoreProgress = 100;
            snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Installed %s to SMB APPS!", item->name);
            gPS5StoreState = 2;
        } else {
            snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Failed to extract PSU package to SMB.");
            gPS5StoreState = 3;
        }
    } else if (err == 0) {
        snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Empty download received.");
        gPS5StoreState = 3;
    } else {
        gPS5StoreState = 3;
    }

    remove(tmpPsuPath);
    free(buf);
    gPS5StoreBusy = 0;
}

void ps5StoreOpen(void)
{
    if (!ps5StoreIsSmbReady()) {
        ps5AppsSetToast("Homebrew Store needs SMB (connect in Settings)");
        return;
    }
    gPS5StoreOpen = 1;
    gPS5StoreState = 0;
    gPS5StoreProgress = 0;
    gPS5StoreCancel = 0;
    gPS5StoreStatusMsg[0] = '\0';
    gPS5StoreInstalledDirty = 0;
    ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5StoreCheckInstalledTask);
}

void ps5StoreClose(void)
{
    if (gPS5StoreBusy) {
        gPS5StoreCancel = 1;
        return;
    }
    gPS5StoreOpen = 0;
    gPS5StoreState = 0;
    if (gPS5StoreInstalledDirty) {
        gPS5StoreInstalledDirty = 0;
        ps5QueueAppsScan(1);
    }
}

void ps5StoreStartDownload(int index)
{
    if (gPS5StoreBusy || index < 0 || index >= PS5_STORE_CATALOG_COUNT || !ps5StoreIsSmbReady())
        return;
    gPS5StoreDownloadIdx = index;
    gPS5StoreBusy = 1;
    gPS5StoreCancel = 0;
    gPS5StoreState = 1;
    gPS5StoreProgress = 0;
    snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "Preparing download...");
    if (ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5StoreDownloadTask) < 0) {
        gPS5StoreBusy = 0;
        gPS5StoreState = 3;
        snprintf(gPS5StoreStatusMsg, sizeof(gPS5StoreStatusMsg), "IO queue busy. Try again.");
    }
}

static int ps5FilesCopySingleFile(const char *srcPath, const char *dstPath)
{
    int srcFd, dstFd;
    struct stat st;
    unsigned long long total = 0;
    unsigned long long done = 0;
    u8 *buf;
    int r, w;
    const int bufSize = 32768;

    if (strcasecmp(srcPath, dstPath) == 0)
        return 0;

    if (stat(srcPath, &st) == 0 && st.st_size > 0)
        total = (unsigned long long)st.st_size;

    srcFd = open(srcPath, O_RDONLY);
    if (srcFd < 0)
        return -1;

    dstFd = open(dstPath, O_WRONLY | O_CREAT | O_TRUNC);
    if (dstFd < 0) {
        close(srcFd);
        return -1;
    }

    buf = (u8 *)malloc(bufSize);
    if (buf == NULL) {
        close(srcFd);
        close(dstFd);
        return -1;
    }

    while ((r = read(srcFd, buf, bufSize)) > 0) {
        w = write(dstFd, buf, r);
        if (w != r) {
            free(buf);
            close(srcFd);
            close(dstFd);
            unlink(dstPath);
            return -1;
        }
        done += (unsigned long long)w;
        if (total > 0) {
            int pct = (int)((done * 100ULL) / total);
            if (pct > 100) pct = 100;
            gPS5FilesOpPercent = pct;
        }
    }

    free(buf);
    close(srcFd);
    close(dstFd);
    gPS5FilesOpPercent = 100;
    return (r < 0) ? -1 : 0;
}

static int ps5FilesCopyRecursive(const char *srcPath, const char *dstPath, int isDir, int depth)
{
    DIR *dir;
    struct dirent *entry;
    int srcLen;

    if (depth > 10)
        return -1;

    // Guard against copying a directory into itself
    srcLen = strlen(srcPath);
    if (strncasecmp(dstPath, srcPath, srcLen) == 0 && (dstPath[srcLen] == '\0' || dstPath[srcLen] == '/'))
        return -1;

    if (!isDir) {
        snprintf(gPS5FilesOpMessage, sizeof(gPS5FilesOpMessage), "Copying %s...", ps5AppsBaseName(srcPath));
        return ps5FilesCopySingleFile(srcPath, dstPath);
    }

    mkdir(dstPath, 0777);
    dir = opendir(srcPath);
    if (dir == NULL)
        return -1;

    while ((entry = readdir(dir)) != NULL) {
        char childSrc[PS5_FILES_PATH_MAX];
        char childDst[PS5_FILES_PATH_MAX];
        struct stat st;
        int childDir = 0;

        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;

        ps5FilesJoinPath(childSrc, sizeof(childSrc), srcPath, entry->d_name);
        ps5FilesJoinPath(childDst, sizeof(childDst), dstPath, entry->d_name);

        if (entry->d_type == DT_DIR)
            childDir = 1;
        else if (stat(childSrc, &st) == 0 && S_ISDIR(st.st_mode))
            childDir = 1;

        if (ps5FilesCopyRecursive(childSrc, childDst, childDir, depth + 1) < 0) {
            closedir(dir);
            return -1;
        }
    }

    closedir(dir);
    return 0;
}

static int ps5FilesDeleteRecursive(const char *path, int isDir, int depth)
{
    DIR *dir;
    struct dirent *entry;

    if (depth > 10)
        return -1;

    if (!isDir) {
        int rc = unlink(path);
        if (rc < 0)
            rc = remove(path);
        return rc;
    }

    dir = opendir(path);
    if (dir != NULL) {
        while ((entry = readdir(dir)) != NULL) {
            char child[PS5_FILES_PATH_MAX];
            struct stat st;
            int childDir = 0;

            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
                continue;

            ps5FilesJoinPath(child, sizeof(child), path, entry->d_name);
            if (entry->d_type == DT_DIR)
                childDir = 1;
            else if (stat(child, &st) == 0 && S_ISDIR(st.st_mode))
                childDir = 1;

            ps5FilesDeleteRecursive(child, childDir, depth + 1);
        }
        closedir(dir);
    }

    return rmdir(path);
}

static void ps5FilesPasteTask(void)
{
    char dstPath[PS5_FILES_PATH_MAX];
    int ok = 0;

    gPS5FilesBusy = 1;
    gPS5FilesOpPercent = 0;
    snprintf(gPS5FilesOpMessage, sizeof(gPS5FilesOpMessage), "%s %s...",
             gPS5FilesClipMode == 2 ? "Moving" : "Copying", gPS5FilesClipName);

    if (gPS5FilesCurrentPath[0] != '\0' && gPS5FilesClipPath[0] != '\0' && gPS5FilesClipName[0] != '\0') {
        ps5FilesJoinPath(dstPath, sizeof(dstPath), gPS5FilesCurrentPath, gPS5FilesClipName);

        if (gPS5FilesClipMode == 2 && rename(gPS5FilesClipPath, dstPath) == 0) {
            ok = 1;
        } else if (ps5FilesCopyRecursive(gPS5FilesClipPath, dstPath, gPS5FilesClipIsDir, 0) == 0) {
            if (gPS5FilesClipMode == 2)
                ps5FilesDeleteRecursive(gPS5FilesClipPath, gPS5FilesClipIsDir, 0);
            ok = 1;
        }
    }

    if (ok) {
        if (gPS5FilesClipMode == 2) {
            gPS5FilesClipMode = 0;
            gPS5FilesClipPath[0] = '\0';
            gPS5FilesClipName[0] = '\0';
            ps5FilesSetToast("Moved successfully!");
        } else {
            ps5FilesSetToast("Pasted successfully!");
        }
    } else {
        ps5FilesSetToast("Paste failed!");
    }

    ps5FilesScanTask();
}

static void ps5FilesDeleteTask(void)
{
    int rc;

    gPS5FilesBusy = 1;
    gPS5FilesOpPercent = 50;
    snprintf(gPS5FilesOpMessage, sizeof(gPS5FilesOpMessage), "Deleting %s...", ps5AppsBaseName(gPS5FilesPendingDeletePath));

    rc = ps5FilesDeleteRecursive(gPS5FilesPendingDeletePath, gPS5FilesPendingDeleteIsDir, 0);
    if (rc == 0)
        ps5FilesSetToast("Deleted successfully!");
    else
        ps5FilesSetToast("Delete failed!");

    gPS5FilesPendingDeletePath[0] = '\0';
    ps5FilesScanTask();
}

static void ps5HandleFilesTabInput(void)
{
    if (!gPS5FilesScanned && !gPS5FilesBusy)
        ps5QueueFilesScan(0);

    if (gPS5FilesBusy)
        return;

    // Delete confirmation modal
    if (gPS5FilesConfirmOpen) {
        if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
            sfxPlay(SFX_CURSOR);
            gPS5FilesConfirmFocus = !gPS5FilesConfirmFocus;
        } else if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
            gPS5FilesConfirmOpen = 0;
            if (gPS5FilesConfirmFocus && gPS5FilesSelected >= 0 && gPS5FilesSelected < gPS5FilesItemCount &&
                !gPS5Files[gPS5FilesSelected].isParent && !gPS5Files[gPS5FilesSelected].isDevice) {
                sfxPlay(SFX_CONFIRM);
                strncpy(gPS5FilesPendingDeletePath, gPS5Files[gPS5FilesSelected].path, sizeof(gPS5FilesPendingDeletePath) - 1);
                gPS5FilesPendingDeletePath[sizeof(gPS5FilesPendingDeletePath) - 1] = '\0';
                gPS5FilesPendingDeleteIsDir = gPS5Files[gPS5FilesSelected].isDir;
                gPS5FilesBusy = 1;
                if (ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5FilesDeleteTask) < 0)
                    gPS5FilesBusy = 0;
            } else {
                sfxPlay(SFX_CANCEL);
            }
        } else if (getKeyOn(KEY_CIRCLE)) {
            sfxPlay(SFX_CANCEL);
            gPS5FilesConfirmOpen = 0;
        }
        return;
    }

    // Triangle File Action Menu modal (0: Copy, 1: Cut, 2: Paste, 3: New Folder, 4: Rename, 5: Delete, 6: Refresh)
    if (gPS5FilesActionMenuOpen) {
        const int actionCount = 7;
        int hasFileSel = (gPS5FilesCurrentPath[0] != '\0' && gPS5FilesItemCount > 0 &&
                          gPS5FilesSelected >= 0 && gPS5FilesSelected < gPS5FilesItemCount &&
                          !gPS5Files[gPS5FilesSelected].isParent && !gPS5Files[gPS5FilesSelected].isDevice);

        if (getKey(KEY_UP)) {
            sfxPlay(SFX_CURSOR);
            gPS5FilesActionSel = gPS5FilesActionSel > 0 ? gPS5FilesActionSel - 1 : actionCount - 1;
        } else if (getKey(KEY_DOWN)) {
            sfxPlay(SFX_CURSOR);
            gPS5FilesActionSel = (gPS5FilesActionSel + 1) % actionCount;
        } else if (getKeyOn(KEY_CIRCLE) || getKeyOn(KEY_TRIANGLE)) {
            sfxPlay(SFX_CANCEL);
            gPS5FilesActionMenuOpen = 0;
        } else if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
            gPS5FilesActionMenuOpen = 0;
            switch (gPS5FilesActionSel) {
                case 0: // Copy
                    if (hasFileSel) {
                        sfxPlay(SFX_CONFIRM);
                        strncpy(gPS5FilesClipPath, gPS5Files[gPS5FilesSelected].path, sizeof(gPS5FilesClipPath) - 1);
                        gPS5FilesClipPath[sizeof(gPS5FilesClipPath) - 1] = '\0';
                        strncpy(gPS5FilesClipName, gPS5Files[gPS5FilesSelected].name, sizeof(gPS5FilesClipName) - 1);
                        gPS5FilesClipName[sizeof(gPS5FilesClipName) - 1] = '\0';
                        gPS5FilesClipIsDir = gPS5Files[gPS5FilesSelected].isDir;
                        gPS5FilesClipMode = 1;
                        ps5FilesSetToast("Copied to clipboard");
                    } else {
                        sfxPlay(SFX_MESSAGE);
                    }
                    break;
                case 1: // Cut / Move
                    if (hasFileSel) {
                        sfxPlay(SFX_CONFIRM);
                        strncpy(gPS5FilesClipPath, gPS5Files[gPS5FilesSelected].path, sizeof(gPS5FilesClipPath) - 1);
                        gPS5FilesClipPath[sizeof(gPS5FilesClipPath) - 1] = '\0';
                        strncpy(gPS5FilesClipName, gPS5Files[gPS5FilesSelected].name, sizeof(gPS5FilesClipName) - 1);
                        gPS5FilesClipName[sizeof(gPS5FilesClipName) - 1] = '\0';
                        gPS5FilesClipIsDir = gPS5Files[gPS5FilesSelected].isDir;
                        gPS5FilesClipMode = 2;
                        ps5FilesSetToast("Ready to move (Paste)");
                    } else {
                        sfxPlay(SFX_MESSAGE);
                    }
                    break;
                case 2: // Paste
                    if (gPS5FilesCurrentPath[0] != '\0' && gPS5FilesClipMode != 0 && gPS5FilesClipPath[0] != '\0') {
                        sfxPlay(SFX_CONFIRM);
                        gPS5FilesBusy = 1;
                        if (ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5FilesPasteTask) < 0)
                            gPS5FilesBusy = 0;
                    } else {
                        sfxPlay(SFX_MESSAGE);
                        ps5FilesSetToast("Open a folder & copy first");
                    }
                    break;
                case 3: // New Folder
                    if (gPS5FilesCurrentPath[0] != '\0') {
                        char folderName[64] = "NewFolder";
                        if (diaShowKeyb(folderName, sizeof(folderName), 0, "New Folder Name") && folderName[0] != '\0') {
                            char newPath[PS5_FILES_PATH_MAX];
                            ps5FilesJoinPath(newPath, sizeof(newPath), gPS5FilesCurrentPath, folderName);
                            if (mkdir(newPath, 0777) == 0) {
                                sfxPlay(SFX_CONFIRM);
                                ps5FilesSetToast("Folder created!");
                            } else {
                                sfxPlay(SFX_MESSAGE);
                                ps5FilesSetToast("Could not create folder");
                            }
                            ps5QueueFilesScan(1);
                        }
                    } else {
                        sfxPlay(SFX_MESSAGE);
                    }
                    break;
                case 4: // Rename
                    if (hasFileSel) {
                        char newName[PS5_FILES_NAME_MAX];
                        strncpy(newName, gPS5Files[gPS5FilesSelected].name, sizeof(newName) - 1);
                        newName[sizeof(newName) - 1] = '\0';
                        if (diaShowKeyb(newName, sizeof(newName), 0, "Rename Item") && newName[0] != '\0' &&
                            strcmp(newName, gPS5Files[gPS5FilesSelected].name) != 0) {
                            char newPath[PS5_FILES_PATH_MAX];
                            ps5FilesJoinPath(newPath, sizeof(newPath), gPS5FilesCurrentPath, newName);
                            if (rename(gPS5Files[gPS5FilesSelected].path, newPath) == 0) {
                                sfxPlay(SFX_CONFIRM);
                                ps5FilesSetToast("Renamed successfully!");
                            } else {
                                sfxPlay(SFX_MESSAGE);
                                ps5FilesSetToast("Rename failed");
                            }
                            ps5QueueFilesScan(1);
                        }
                    } else {
                        sfxPlay(SFX_MESSAGE);
                    }
                    break;
                case 5: // Delete
                    if (hasFileSel) {
                        sfxPlay(SFX_CONFIRM);
                        gPS5FilesConfirmOpen = 1;
                        gPS5FilesConfirmFocus = 0; // Default to No for safety
                    } else {
                        sfxPlay(SFX_MESSAGE);
                    }
                    break;
                case 6: // Refresh
                    sfxPlay(SFX_CONFIRM);
                    ps5QueueFilesScan(1);
                    break;
            }
        }
        return;
    }

    setButtonDelay(KEY_UP, 110);
    setButtonDelay(KEY_DOWN, 110);

    if (getKey(KEY_UP)) {
        if (gPS5FilesItemCount > 0) {
            sfxPlay(SFX_CURSOR);
            gPS5FilesSelected = gPS5FilesSelected > 0 ? gPS5FilesSelected - 1 : gPS5FilesItemCount - 1;
        }
    } else if (getKey(KEY_DOWN)) {
        if (gPS5FilesItemCount > 0) {
            sfxPlay(SFX_CURSOR);
            gPS5FilesSelected = (gPS5FilesSelected + 1) % gPS5FilesItemCount;
        }
    } else if (getKeyOn(KEY_CIRCLE)) {
        if (gPS5FilesCurrentPath[0] != '\0') {
            sfxPlay(SFX_CANCEL);
            ps5FilesGoUp();
        }
    } else if (getKeyOn(KEY_SQUARE)) {
        sfxPlay(SFX_CONFIRM);
        ps5QueueFilesScan(1);
    } else if (getKeyOn(KEY_TRIANGLE)) {
        sfxPlay(SFX_CONFIRM);
        gPS5FilesActionMenuOpen = 1;
        gPS5FilesActionSel = 0;
    } else if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
        if (gPS5FilesItemCount > 0 && gPS5FilesSelected >= 0 && gPS5FilesSelected < gPS5FilesItemCount) {
            ps5_file_item_t *cur = &gPS5Files[gPS5FilesSelected];
            if (cur->isParent) {
                sfxPlay(SFX_CANCEL);
                ps5FilesGoUp();
            } else if (cur->isDir) {
                sfxPlay(SFX_CONFIRM);
                strncpy(gPS5FilesCurrentPath, cur->path, sizeof(gPS5FilesCurrentPath) - 1);
                gPS5FilesCurrentPath[sizeof(gPS5FilesCurrentPath) - 1] = '\0';
                gPS5FilesSelected = 0;
                ps5QueueFilesScan(1);
            } else if (ps5AppsNameEndsWithElf(cur->name)) {
                sfxPlay(SFX_CONFIRM);
                ps5DrawAppLaunchTransition();
                sysExecElf(cur->path);
            } else {
                // Non-ELF file: open Action Menu directly for Copy/Move/Rename/Delete
                sfxPlay(SFX_CONFIRM);
                gPS5FilesActionMenuOpen = 1;
                gPS5FilesActionSel = 0;
            }
        }
    }
}

static void ps5CaptureControllerLogStep(void)
{
    u8 raw[72];
    unsigned int vid, pid, reportLen;
    char bytes[170];

    ps5ReadControllerRaw(raw);
    vid = raw[0] | (raw[1] << 8);
    pid = raw[2] | (raw[3] << 8);
    reportLen = raw[5] ? raw[5] : 64;
    ps5FormatControllerBytes(bytes, sizeof(bytes), raw + 8, reportLen);

    snprintf(gPS5ControllerLogLines[gPS5ControllerLogStep], sizeof(gPS5ControllerLogLines[gPS5ControllerLogStep]),
             "%s:\nVID=%04X PID=%04X LEN=%u\n%s",
             ps5ControllerLogSteps[gPS5ControllerLogStep], vid, pid, reportLen, bytes);

    if (gPS5ControllerLogStep + 1 > gPS5ControllerLogCaptured)
        gPS5ControllerLogCaptured = gPS5ControllerLogStep + 1;

    if (ps5ControllerLogSteps[gPS5ControllerLogStep + 1] != NULL)
        gPS5ControllerLogStep++;

    snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Captured. Cross: next  Square: save  Circle: close");
}

static int ps5WriteControllerLogPath(const char *path)
{
    int fd;
    int i;
    char line[256];
    char writablePath[64];

    snprintf(writablePath, sizeof(writablePath), "%s", path);
    fd = openFile(writablePath, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0)
        return 0;

    snprintf(line, sizeof(line), "PS2L Controller Raw Log\n%s\n\n", gPS5ControllerLogDevice);
    write(fd, line, strlen(line));

    for (i = 0; ps5ControllerLogSteps[i] != NULL; i++) {
        if (gPS5ControllerLogLines[i][0]) {
            write(fd, gPS5ControllerLogLines[i], strlen(gPS5ControllerLogLines[i]));
            write(fd, "\n\n", 2);
        }
    }

    close(fd);
    return 1;
}

static void ps5SaveControllerLog(void)
{
    mkdir("mc0:/PS2L", 0777);
    if (ps5WriteControllerLogPath("mc0:/PS2L/CTRL_LOG.TXT")) {
        snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Saved: mc0:/PS2L/CTRL_LOG.TXT");
        return;
    }

    mkdir("mc1:/PS2L", 0777);
    if (ps5WriteControllerLogPath("mc1:/PS2L/CTRL_LOG.TXT")) {
        snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Saved: mc1:/PS2L/CTRL_LOG.TXT");
        return;
    }

    snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Save failed. Check memory card.");
}

static void ps5LoadSmbGamesTask(void)
{
    item_list_t *eth = ethGetObject(0);

    if (eth != NULL) {
        if (eth->enabled && !ethIsNetworkLinkUp()) {
            ethClearGameList();
            gNetworkStartup = ERROR_ETH_LINK_FAIL;
            gPS5SmbLoadStatus = 2;
            return;
        }
        if (eth->itemInit != NULL && (!eth->enabled || gNetworkStartup != 0))
            eth->itemInit(eth);
        if (!ethIsNetworkLinkUp()) {
            ethClearGameList();
            gNetworkStartup = ERROR_ETH_LINK_FAIL;
            gPS5SmbLoadStatus = 2;
            return;
        }
        if (eth->itemUpdate != NULL)
            eth->itemUpdate(eth);
    }

    gPS5SmbLoadStatus = 2;
}

static void ps5QueueSmbLoad(void)
{
    item_list_t *eth = ethGetObject(0);

    if (gPS5SmbPromptState == 2 || gPS5SmbLoadStatus == 1)
        return;

    if (eth == NULL) {
        gPS5SmbPromptState = 1;
        gPS5SmbDialogState = 0;
        gPS5SmbUiLoading = 0;
        gPS5SmbHadGamesBeforeLoad = 0;
        return;
    }

    gPS5SmbHadGamesBeforeLoad = eth->itemGetCount != NULL ? eth->itemGetCount(eth) > 0 : 0;

    if (gNetworkStartup == 0) {
        gNetworkStartup = ERROR_ETH_SMB_CONN;
    }

    gPS5SmbPromptState = 2;
    gPS5SmbLoadStatus = 1;
    gPS5SmbRefreshQueued = 0;
    gPS5SmbUiLoading = 1;
    gPS5SmbRetryFrame = 0;
    gPS5SmbDialogState = 0;
    if (ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5LoadSmbGamesTask) < 0) {
        gPS5SmbPromptState = 1;
        gPS5SmbLoadStatus = 0;
        gPS5SmbRefreshQueued = 0;
        gPS5SmbUiLoading = 0;
        gPS5SmbHadGamesBeforeLoad = 0;
    }
}

static int ps5SmbRefreshIsBusy(void)
{
    return gPS5SmbPromptState == 2 || gPS5SmbLoadStatus == 1 || gPS5SmbRefreshQueued || gPS5SmbUiLoading || ioHasPendingRequests();
}

static int ps5SmbKnownLinkDown(void)
{
    item_list_t *eth = ethGetObject(0);

    return eth != NULL && eth->enabled && gNetworkStartup == ERROR_ETH_LINK_FAIL && !ethIsNetworkLinkUp();
}

static int ps5SmbOperationActive(void)
{
    return gPS5SmbPromptState == 2 || gPS5SmbLoadStatus == 1 || gPS5SmbRefreshQueued || gPS5SmbUiLoading;
}

static int ps5SmbConsumeInputWhileBusy(void)
{
    return 0;
}

static int ps5CanStartSmbLoad(void)
{
    extern int guiFrameId;

    if (bdmIsDeviceLoading() || ioHasPendingRequests())
        return 0;

    if (gPS5SmbRetryFrame && guiFrameId - (int)gPS5SmbRetryFrame < 180)
        return 0;

    if (selected_item != NULL && selected_item->item != NULL && selected_item->item->current != NULL)
        return 1;

    if (gPS5SmbAutoStartFrame == 0)
        gPS5SmbAutoStartFrame = guiFrameId;

    return guiFrameId >= (int)gPS5SmbAutoStartFrame && guiFrameId - (int)gPS5SmbAutoStartFrame > 180;
}

static void ps5UpdateSmbDialog(void)
{
    extern int guiFrameId;

    if (gPS5SmbPromptState != 2 || gPS5SmbLoadStatus == 1)
        return;

    if (gPS5SmbLoadStatus == 2 && gNetworkStartup == 0 && !gPS5SmbRefreshQueued) {
        oplRefreshMergedGameList();
        gPS5SmbRefreshQueued = 1;
        return;
    }

    if (gPS5SmbRefreshQueued && ioHasPendingRequests())
        return;

    if (gPS5SmbLoadStatus == 2 && gNetworkStartup != 0) {
        if (ioHasPendingRequests())
            return;

        if (gPS5SmbHadGamesBeforeLoad && !gPS5SmbRefreshQueued) {
            oplRefreshMergedGameList();
            gPS5SmbRefreshQueued = 1;
            return;
        }

        gPS5SmbDialogState = 0;
        int shouldRetry = 0;
        if (gPS5SmbManualRefreshFrame != 0) {
            shouldRetry = 0;
            gPS5SmbManualRefreshFrame = 0;
        }
        gPS5SmbPromptState = shouldRetry ? 0 : 1;
        gPS5SmbLoadStatus = 0;
        gPS5SmbRefreshQueued = 0;
        gPS5SmbHadGamesBeforeLoad = 0;
        gPS5SmbUiLoading = 0;
        gPS5SmbRetryFrame = shouldRetry ? guiFrameId : 0;
        return;
    }

    gPS5SmbDialogState = 0;
    gPS5SmbPromptState = 1;
    gPS5SmbLoadStatus = 0;
    gPS5SmbRefreshQueued = 0;
    gPS5SmbHadGamesBeforeLoad = 0;
    gPS5SmbUiLoading = 0;
    gPS5SmbRetryFrame = 0;
    gPS5SmbManualRefreshFrame = 0;
}

static void ps5CheckSmbConnectionTask(void)
{
    item_list_t *eth = ethGetObject(0);
    if (eth != NULL) {
        if (eth->itemCleanUp != NULL)
            eth->itemCleanUp(eth, 0);
        gNetworkStartup = ERROR_ETH_NOT_STARTED;
        if (eth->itemInit != NULL)
            eth->itemInit(eth);
    }
}

static void ps5UpdateSmbCheckDialog(void)
{
    if (gPS5SmbCheckDialogState != 1)
        return;

    if (ioHasPendingRequests())
        return;

    if (gNetworkStartup == 0) {
        gPS5SmbCheckDialogState = 2; // Success
        snprintf(gPS5SmbCheckDialogMessage, sizeof(gPS5SmbCheckDialogMessage),
                 "Connection successful!\n\nFound %d games on the SMB share.", ethGetObject(0) ? ethGetObject(0)->itemGetCount(ethGetObject(0)) : 0);
    } else {
        gPS5SmbCheckDialogState = 3; // Error
        char errorDetail[128];
        switch (gNetworkStartup) {
            case ERROR_ETH_MODULE_NETIF_FAILURE:
                strncpy(errorDetail, "Network interface failure.", sizeof(errorDetail));
                break;
            case ERROR_ETH_MODULE_SMBMAN_FAILURE:
                strncpy(errorDetail, "Failed to load SMB modules.", sizeof(errorDetail));
                break;
            case ERROR_ETH_SMB_CONN:
                strncpy(errorDetail, "Cannot connect to SMB server. Check IP and port.", sizeof(errorDetail));
                break;
            case ERROR_ETH_SMB_LOGON:
                strncpy(errorDetail, "Logon failed. Check username and password.", sizeof(errorDetail));
                break;
            case ERROR_ETH_SMB_OPENSHARE:
                strncpy(errorDetail, "Cannot open share. Check share name.", sizeof(errorDetail));
                break;
            case ERROR_ETH_SMB_LISTSHARES:
                strncpy(errorDetail, "Cannot list shares on server.", sizeof(errorDetail));
                break;
            case ERROR_ETH_SMB_LISTGAMES:
                strncpy(errorDetail, "Cannot list games in share.", sizeof(errorDetail));
                break;
            case ERROR_ETH_LINK_FAIL:
                strncpy(errorDetail, "Ethernet link down. Check cable.", sizeof(errorDetail));
                break;
            case ERROR_ETH_DHCP_FAIL:
                strncpy(errorDetail, "DHCP configuration failed.", sizeof(errorDetail));
                break;
            default:
                snprintf(errorDetail, sizeof(errorDetail), "Unknown error code: %d", gNetworkStartup);
                break;
        }
        snprintf(gPS5SmbCheckDialogMessage, sizeof(gPS5SmbCheckDialogMessage),
                 "Connection failed!\n\nDetails: %s", errorDetail);
    }
}

static int ps5HandleSmbCheckDialogInput(void)
{
    ps5UpdateSmbCheckDialog();
    if (gPS5SmbCheckDialogState == 0)
        return 0;

    if (gPS5SmbCheckDialogState == 2 || gPS5SmbCheckDialogState == 3) {
        if (getKeyOn(KEY_CIRCLE)) {
            sfxPlay(SFX_CANCEL);
            gPS5SmbCheckDialogState = 0;
            oplRefreshMergedGameList();
        }
    }
    return 1;
}

static int ps5HandleSmbDialogInput(void)
{
    extern int gSelectButton;

    ps5UpdateSmbDialog();
    if (gPS5SmbDialogState == 0)
        return 0;

    if (gPS5SmbDialogState == 1) {
        if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
            sfxPlay(SFX_CURSOR);
            gPS5SmbDialogFocus = !gPS5SmbDialogFocus;
        }
        if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
            if (gPS5SmbDialogFocus) {
                sfxPlay(SFX_CONFIRM);
                ps5QueueSmbLoad();
            } else {
                sfxPlay(SFX_CANCEL);
                gPS5SmbPromptState = 1;
                gPS5SmbDialogState = 0;
            }
        } else if (getKeyOn(KEY_CIRCLE) || getKeyOn(KEY_TRIANGLE)) {
            sfxPlay(SFX_CANCEL);
            gPS5SmbPromptState = 1;
            gPS5SmbDialogState = 0;
        }
    } else if (gPS5SmbDialogState == 3 || gPS5SmbDialogState == 4) {
        if (getKeyOn(KEY_CROSS) || getKeyOn(KEY_CIRCLE) || getKeyOn(KEY_TRIANGLE) || getKeyOn(gSelectButton)) {
            sfxPlay(SFX_CONFIRM);
            gPS5SmbDialogState = 0;
        }
    }

    return 1;
}

static void ps5CopySmbSettingsToTemp(void)
{
    snprintf(gPS5TempSmbIp, sizeof(gPS5TempSmbIp), "%d.%d.%d.%d", pc_ip[0], pc_ip[1], pc_ip[2], pc_ip[3]);
    strncpy(gPS5TempSmbName, gPCShareNBAddress, sizeof(gPS5TempSmbName) - 1);
    gPS5TempSmbName[sizeof(gPS5TempSmbName) - 1] = '\0';
    strncpy(gPS5TempSmbShare, gPCShareName, sizeof(gPS5TempSmbShare) - 1);
    gPS5TempSmbShare[sizeof(gPS5TempSmbShare) - 1] = '\0';
    strncpy(gPS5TempSmbUser, gPCUserName, sizeof(gPS5TempSmbUser) - 1);
    gPS5TempSmbUser[sizeof(gPS5TempSmbUser) - 1] = '\0';
    strncpy(gPS5TempSmbPassword, gPCPassword, sizeof(gPS5TempSmbPassword) - 1);
    gPS5TempSmbPassword[sizeof(gPS5TempSmbPassword) - 1] = '\0';
    strncpy(gPS5TempSmbPrefix, gETHPrefix, sizeof(gPS5TempSmbPrefix) - 1);
    gPS5TempSmbPrefix[sizeof(gPS5TempSmbPrefix) - 1] = '\0';
    gPS5TempEthEnabled = gETHStartMode != START_MODE_DISABLED;
    gPS5TempSmbAddressType = gPCShareAddressIsNetBIOS ? 1 : 0;
    gPS5TempSmbDhcp = ps2_ip_use_dhcp ? 1 : 0;
    gPS5TempSmbPort = gPCPort > 0 ? gPCPort : 445;
    gPS5TempSmbCache = smbCacheSize;
}

static void ps5ApplyTempSmbSettings(void)
{
    int ip0 = 0, ip1 = 0, ip2 = 0, ip3 = 0;

    if (sscanf(gPS5TempSmbIp, "%d.%d.%d.%d", &ip0, &ip1, &ip2, &ip3) == 4) {
        pc_ip[0] = ip0;
        pc_ip[1] = ip1;
        pc_ip[2] = ip2;
        pc_ip[3] = ip3;
    }

    gETHStartMode = gPS5TempEthEnabled ? START_MODE_AUTO : START_MODE_DISABLED;
    gPCShareAddressIsNetBIOS = gPS5TempSmbAddressType ? 1 : 0;
    ps2_ip_use_dhcp = gPS5TempSmbDhcp ? 1 : 0;
    gPCPort = gPS5TempSmbPort > 0 ? gPS5TempSmbPort : 445;
    smbCacheSize = gPS5TempSmbCache;

    strncpy(gPCShareNBAddress, gPS5TempSmbName, sizeof(gPCShareNBAddress) - 1);
    gPCShareNBAddress[sizeof(gPCShareNBAddress) - 1] = '\0';
    strncpy(gPCShareName, gPS5TempSmbShare, sizeof(gPCShareName) - 1);
    gPCShareName[sizeof(gPCShareName) - 1] = '\0';
    strncpy(gPCUserName, gPS5TempSmbUser, sizeof(gPCUserName) - 1);
    gPCUserName[sizeof(gPCUserName) - 1] = '\0';
    strncpy(gPCPassword, gPS5TempSmbPassword, sizeof(gPCPassword) - 1);
    gPCPassword[sizeof(gPCPassword) - 1] = '\0';
    strncpy(gETHPrefix, gPS5TempSmbPrefix, sizeof(gETHPrefix) - 1);
    gETHPrefix[sizeof(gETHPrefix) - 1] = '\0';
}

static void ps5EditSmbText(char *value, int maxLen, int hideText, const char *title)
{
    char tmp[CONFIG_KEY_VALUE_LEN];

    strncpy(tmp, value, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';
    if (diaShowKeyb(tmp, maxLen, hideText, title)) {
        strncpy(value, tmp, maxLen - 1);
        value[maxLen - 1] = '\0';
    }
}

static void ps5EditSmbInt(int *value, int min, int max, const char *title)
{
    char tmp[16];
    int parsed;

    snprintf(tmp, sizeof(tmp), "%d", *value);
    if (diaShowKeyb(tmp, sizeof(tmp), 0, title)) {
        parsed = atoi(tmp);
        if (parsed < min)
            parsed = min;
        else if (parsed > max)
            parsed = max;
        *value = parsed;
    }
}

static void ps5StartSmbConnectionCheck(void)
{
    if (gPS5SmbCheckDialogState == 1)
        return;

    ps5ApplyTempSmbSettings();
    gPS5SmbCheckDialogState = 1;
    strncpy(gPS5SmbCheckDialogMessage, "Connecting to SMB server...", sizeof(gPS5SmbCheckDialogMessage));
    gPS5SmbCheckDialogMessage[sizeof(gPS5SmbCheckDialogMessage) - 1] = '\0';
    ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5CheckSmbConnectionTask);
}

static void ps5SaveSettings(void)
{
    extern int gPS5TempVMode;
    extern int gVMode;
    extern unsigned int gPS5SaveNotifyFrame;
    extern unsigned int gPS5SaveBusyFrame;
    extern int guiFrameId;
    extern int gPS5UISound;
    extern int gPS5ShowCoverImages;
    extern int gPS5ShowGamesLogo;
    extern int gPS5SortMode;
    extern int gSelectButton;

    if (gVMode != gPS5TempVMode) {
        if (!guiConfirmVideoModeChange())
            return;

        int oldMode = gVMode;
        gVMode = gPS5TempVMode;
        applyConfig(-1, -1, 0);

        extern int guiConfirmVideoMode(void);
        if (guiConfirmVideoMode() == 0) {
            gVMode = oldMode;
            gPS5TempVMode = oldMode;
            applyConfig(-1, -1, 0);
            return;
        }
    }

    gPS5UISound = gPS5TempUISound;
    gPS5ShowCoverImages = gPS5TempShowCoverImages;
    gPS5ShowGamesLogo = gPS5TempShowGamesLogo;
    gPS5SortMode = gPS5TempSortMode;
    gSelectButton = gPS5TempSelectButton;
#ifdef PADEMU
    guiGameSetPadEmuGlobalController(gPS5TempControllerType);
#endif
    ps5ApplyTempSmbSettings();

    gPS5SavedUISound = gPS5UISound;
    gPS5SavedShowCoverImages = gPS5ShowCoverImages;
    gPS5SavedShowGamesLogo = gPS5ShowGamesLogo;
    gPS5SavedSortMode = gPS5SortMode;
    gPS5SavedSelectButton = gSelectButton;
#ifdef PADEMU
    gPS5SavedControllerType = gPS5TempControllerType;
#endif
    gPS5SavedVMode = gVMode;

    gPS5SaveBusyFrame = guiFrameId;
    saveConfigQuiet(CONFIG_OPL | CONFIG_NETWORK | CONFIG_GAME);
    gPS5SmbPromptState = 1;
    gPS5SmbLoadStatus = 0;
    gPS5SmbRefreshQueued = 0;
    gPS5SmbHadGamesBeforeLoad = 0;
    gPS5SmbUiLoading = 0;
    gPS5SmbRetryFrame = 0;
    gPS5SmbManualRefreshFrame = 0;
    gPS5SaveNotifyFrame = guiFrameId;
}

void menuHandleInputMenu()
{
    if (gPS5Mode) {
        extern int gPS5TempVMode;
        extern int gPS5SubSel;
        extern int gVMode;
        extern int gSelectButton;
        extern unsigned int gPS5SaveNotifyFrame;
        extern int guiFrameId;
        extern int gPS5ActiveTab;
        extern int gPS5UISound;
        extern int gPS5ShowCoverImages;
        extern int gPS5ShowGamesLogo;
        extern int gPS5SortMode;

        if (gPS5SavedVMode == -1) {
            gPS5SavedVMode = gVMode;
            gPS5TempVMode = gVMode;
            gPS5SavedSelectButton = gSelectButton;
            gPS5TempSelectButton = gSelectButton;
            gPS5SavedUISound = gPS5UISound;
            gPS5TempUISound = gPS5UISound;
            gPS5SavedShowCoverImages = gPS5ShowCoverImages;
            gPS5TempShowCoverImages = gPS5ShowCoverImages;
            gPS5SavedShowGamesLogo = gPS5ShowGamesLogo;
            gPS5TempShowGamesLogo = gPS5ShowGamesLogo;
            gPS5SavedSortMode = gPS5SortMode;
            gPS5TempSortMode = gPS5SortMode;
#ifdef PADEMU
            gPS5SavedControllerType = guiGameGetPadEmuGlobalController();
            gPS5TempControllerType = gPS5SavedControllerType;
#endif
            ps5CopySmbSettingsToTemp();
        }
        if (gPS5SubSel > 11)
            gPS5SubSel = 11;

        if (gPS5ControllerLogVisible) {
            ps5UpdateControllerLiveStatus();

            if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CANCEL);
                gPS5ControllerLogVisible = 0;
                gPS5ControllerLogNavTestEnabled = 0;
                gPS5ControllerLogBridgePadData = 0;
                return;
            }
            if (getKeyOn(KEY_TRIANGLE)) {
                sfxPlay(SFX_CONFIRM);
                gPS5ControllerLogNavTestEnabled = !gPS5ControllerLogNavTestEnabled;
                gPS5ControllerLogBridgePadData = 0;
                snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Nav test %s. Xbox input is active only on this screen.", gPS5ControllerLogNavTestEnabled ? "enabled" : "disabled");
                return;
            }
            if (getKeyOn(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5ControllerLogStep = gPS5ControllerLogStep > 0 ? gPS5ControllerLogStep - 1 : gPS5ControllerLogStep;
                return;
            }
            if (getKeyOn(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                if (ps5ControllerLogSteps[gPS5ControllerLogStep + 1] != NULL)
                    gPS5ControllerLogStep++;
                return;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CONFIRM);
                ps5CaptureControllerLogStep();
                return;
            }
            if (getKeyOn(KEY_SQUARE)) {
                sfxPlay(SFX_CONFIRM);
                ps5SaveControllerLog();
                return;
            }
            return;
        }

        if (ps5HandleSmbDialogInput()) {
            return;
        }
        if (ps5HandleSmbCheckDialogInput()) {
            return;
        }
        if (ps5SmbConsumeInputWhileBusy())
            return;

        if (gPS5CoverDownloadStatus == PS5_COVER_DOWNLOAD_PROMPT) {
            if (getKeyOn(KEY_UP) || getKeyOn(KEY_DOWN)) {
                extern int gPS5CoverDownloadMode;
                sfxPlay(SFX_CURSOR);
                gPS5CoverDownloadMode = (gPS5CoverDownloadMode == PS5_COVER_DOWNLOAD_MISSING) ? PS5_COVER_DOWNLOAD_FULL : PS5_COVER_DOWNLOAD_MISSING;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                extern int gPS5CoverDownloadMode;
                int downloadMode = gPS5CoverDownloadMode;
                sfxPlay(SFX_CONFIRM);
                gPS5CoverDownloadStatus = PS5_COVER_DOWNLOAD_IDLE;
                oplStartGameCoverDownload(downloadMode);
            }
            if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CANCEL);
                gPS5CoverDownloadStatus = PS5_COVER_DOWNLOAD_IDLE;
            }
            return;
        }

        if (gPS5CoverDownloadStatus == PS5_COVER_DOWNLOAD_WIP) {
            if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CANCEL);
                oplAbortGameCoverDownload();
            }
            return;
        }
        if (gPS5CoverDownloadStatus != PS5_COVER_DOWNLOAD_IDLE) {
            if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CONFIRM);
                gPS5CoverDownloadStatus = PS5_COVER_DOWNLOAD_IDLE;
            }
            return;
        }

        {
            extern int gPS5SettingsPage;
            if (gPS5SettingsPage == 1) {
                if (getKeyOn(KEY_CIRCLE)) {
                    sfxPlay(SFX_CANCEL);
                    gPS5SettingsPage = 0;
                    return;
                }

                if (getKeyOn(KEY_TRIANGLE)) {
                    sfxPlay(SFX_CONFIRM);
                    ps5StartSmbConnectionCheck();
                    return;
                }

                if (getKeyOn(KEY_SQUARE)) {
                    sfxPlay(SFX_CONFIRM);
                    ps5SaveSettings();
                    return;
                }

                if (getKey(KEY_UP)) {
                    sfxPlay(SFX_CURSOR);
                    gPS5SmbSettingsSel = gPS5SmbSettingsSel > 0 ? gPS5SmbSettingsSel - 1 : PS5_SMB_SETTINGS_COUNT - 1;
                } else if (getKey(KEY_DOWN)) {
                    sfxPlay(SFX_CURSOR);
                    gPS5SmbSettingsSel = gPS5SmbSettingsSel < PS5_SMB_SETTINGS_COUNT - 1 ? gPS5SmbSettingsSel + 1 : 0;
                }

                if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                    sfxPlay(SFX_CURSOR);
                    switch (gPS5SmbSettingsSel) {
                        case 0:
                            gPS5TempEthEnabled = !gPS5TempEthEnabled;
                            break;
                        case 5:
                            gPS5TempSmbAddressType = !gPS5TempSmbAddressType;
                            break;
                        case 7:
                            gPS5TempSmbDhcp = !gPS5TempSmbDhcp;
                            break;
                    }
                }

                if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                    sfxPlay(SFX_CONFIRM);
                    switch (gPS5SmbSettingsSel) {
                        case 0:
                            gPS5TempEthEnabled = !gPS5TempEthEnabled;
                            break;
                        case 1:
                            diaShowIpEditor(gPS5TempSmbIp, sizeof(gPS5TempSmbIp));
                            break;
                        case 2:
                            ps5EditSmbText(gPS5TempSmbShare, sizeof(gPS5TempSmbShare), 0, "SMB Share");
                            break;
                        case 3:
                            ps5EditSmbText(gPS5TempSmbUser, sizeof(gPS5TempSmbUser), 0, "SMB Username");
                            break;
                        case 4:
                            ps5EditSmbText(gPS5TempSmbPassword, sizeof(gPS5TempSmbPassword), 1, "SMB Password");
                            break;
                        case 5:
                            gPS5TempSmbAddressType = !gPS5TempSmbAddressType;
                            break;
                        case 6:
                            ps5EditSmbText(gPS5TempSmbName, sizeof(gPS5TempSmbName), 0, "SMB Server Name");
                            break;
                        case 7:
                            gPS5TempSmbDhcp = !gPS5TempSmbDhcp;
                            break;
                        case 8:
                            ps5EditSmbInt(&gPS5TempSmbPort, 0, 65353, "SMB Port");
                            break;
                        case 9:
                            ps5EditSmbText(gPS5TempSmbPrefix, sizeof(gPS5TempSmbPrefix), 0, "SMB Prefix");
                            break;
                        case 10:
                            ps5EditSmbInt(&gPS5TempSmbCache, 0, 32, "SMB Cache");
                            break;
                    }
                }
                return;
            } else if (gPS5SettingsPage == 2) {
                if (getKeyOn(KEY_CIRCLE)) {
                    sfxPlay(SFX_CANCEL);
                    gPS5SettingsPage = 0;
                    return;
                }

                if (getKeyOn(KEY_SQUARE)) {
                    sfxPlay(SFX_CONFIRM);
                    ps5SaveSettings();
                    return;
                }

                if (getKey(KEY_UP)) {
                    sfxPlay(SFX_CURSOR);
                    gPS5AdvSettingsSel = gPS5AdvSettingsSel > 0 ? gPS5AdvSettingsSel - 1 : PS5_ADV_SETTINGS_COUNT - 1;
                } else if (getKey(KEY_DOWN)) {
                    sfxPlay(SFX_CURSOR);
                    gPS5AdvSettingsSel = (gPS5AdvSettingsSel + 1) % PS5_ADV_SETTINGS_COUNT;
                }

                if (getKey(KEY_LEFT) || getKey(KEY_RIGHT)) {
                    int dir = getKey(KEY_RIGHT) ? 1 : -1;
                    sfxPlay(SFX_CURSOR);
                    switch (gPS5AdvSettingsSel) {
                        case 0: // Aspect Ratio
                            gWideScreen = !gWideScreen;
                            rmSetAspectRatio((gWideScreen == 0) ? RM_ARATIO_4_3 : RM_ARATIO_16_9);
                            break;
                        case 1: // TV Overscan (0..30)
                            gOverscan += dir;
                            if (gOverscan < 0) gOverscan = 0;
                            if (gOverscan > 30) gOverscan = 30;
                            rmSetOverscan(gOverscan);
                            break;
                        case 2: // X Offset (-40..40)
                            gXOff += dir;
                            if (gXOff < -40) gXOff = -40;
                            if (gXOff > 40) gXOff = 40;
                            rmSetDisplayOffset(gXOff, gYOff);
                            break;
                        case 3: // Y Offset (-40..40)
                            gYOff += dir;
                            if (gYOff < -40) gYOff = -40;
                            if (gYOff > 40) gYOff = 40;
                            rmSetDisplayOffset(gXOff, gYOff);
                            break;
                        case 5: // Write Operations
                            gEnableWrite = !gEnableWrite;
                            break;
                        case 6: // Remember Last Played
                            gRememberLastPlayed = !gRememberLastPlayed;
                            break;
                        case 7: // USB / BDM Start Mode (0..2)
                            gBDMStartMode = (gBDMStartMode + dir + 3) % 3;
                            break;
                        case 8: // MX4SIO
                            gEnableMX4SIO = !gEnableMX4SIO;
                            break;
                        case 9: // Internal HDD (APA)
                            gHDDStartMode = (gHDDStartMode + dir + 3) % 3;
                            break;
                        case 10: // Internal HDD (exFAT/GPT)
                            gEnableBdmHDD = !gEnableBdmHDD;
                            break;
                        case 11: // Menu Music (BGM)
                            gEnableBGM = !gEnableBGM;
                            if (gEnableBGM && !isBgmPlaying())
                                bgmStart();
                            else if (!gEnableBGM && isBgmPlaying())
                                bgmStop();
                            break;
                    }
                }

                if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                    sfxPlay(SFX_CONFIRM);
                    switch (gPS5AdvSettingsSel) {
                        case 0:
                            gWideScreen = !gWideScreen;
                            rmSetAspectRatio((gWideScreen == 0) ? RM_ARATIO_4_3 : RM_ARATIO_16_9);
                            break;
                        case 4: // IGR / Exit Path
                            ps5EditSmbText(gExitPath, sizeof(gExitPath), 0, "IGR / Exit ELF Path");
                            break;
                        case 5:
                            gEnableWrite = !gEnableWrite;
                            break;
                        case 6:
                            gRememberLastPlayed = !gRememberLastPlayed;
                            break;
                        case 8:
                            gEnableMX4SIO = !gEnableMX4SIO;
                            break;
                        case 10:
                            gEnableBdmHDD = !gEnableBdmHDD;
                            break;
                        case 11:
                            gEnableBGM = !gEnableBGM;
                            if (gEnableBGM && !isBgmPlaying())
                                bgmStart();
                            else if (!gEnableBGM && isBgmPlaying())
                                bgmStop();
                            break;
                        case 12: // Exit PS2 Loader
                            if (guiMsgBox(_l(_STR_CONFIRMATION_EXIT), 1, NULL))
                                sysExecExit();
                            break;
                        case 13: // Power Off PS2
                            if (guiMsgBox(_l(_STR_CONFIRMATION_POFF), 1, NULL))
                                sysPowerOff();
                            break;
                    }
                }
                return;
            }
        }

        // Triangle key: Back to Games tab, revert changes if not saved
        if (getKeyOn(KEY_TRIANGLE)) {
            sfxPlay(SFX_CANCEL);
            {
                extern int gPS5SettingsPage;
                gPS5SettingsPage = 0;
            }
            if (gVMode != gPS5SavedVMode) {
                gVMode = gPS5SavedVMode;
                applyConfig(-1, -1, 0);
            }
            gPS5UISound = gPS5SavedUISound;
            gPS5ShowCoverImages = gPS5SavedShowCoverImages;
            gPS5ShowGamesLogo = gPS5SavedShowGamesLogo;
            gPS5SortMode = gPS5SavedSortMode;
            gSelectButton = gPS5SavedSelectButton;
            gPS5TempVMode = gPS5SavedVMode;
            gPS5TempSelectButton = gPS5SavedSelectButton;
            gPS5TempUISound = gPS5SavedUISound;
            gPS5TempShowCoverImages = gPS5SavedShowCoverImages;
            gPS5TempShowGamesLogo = gPS5SavedShowGamesLogo;
            gPS5TempSortMode = gPS5SavedSortMode;
#ifdef PADEMU
            gPS5TempControllerType = gPS5SavedControllerType;
#endif
            {
                extern int gPS5SettingsPage;
                gPS5SettingsPage = 0;
            }
            gPS5ActiveTab = 0;
            return;
        }

        if (getKeyOn(KEY_SQUARE)) {
            sfxPlay(SFX_CONFIRM);
            ps5SaveSettings();
            return;
        }

        if (gPS5SubSel == 10) { // Focus is on Color Theme (live Frutiger Aero color pack switcher!)
            if (getKeyOn(KEY_LEFT)) {
                sfxPlay(SFX_CURSOR);
                gPS5AeroPalette = (gPS5AeroPalette + 3) % 4;
                thmRebuildAeroWallpaper();
            } else if (getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5AeroPalette = (gPS5AeroPalette + 1) % 4;
                thmRebuildAeroWallpaper();
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 7; // Move up to Game Covers card
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 11; // Move down to Bubble Screensaver
            }
        } else if (gPS5SubSel == 11) { // Focus is on Bubble Screensaver
            if (getKeyOn(KEY_LEFT)) {
                sfxPlay(SFX_CURSOR);
                gPS5Screensaver = (gPS5Screensaver + 3) % 4;
            } else if (getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5Screensaver = (gPS5Screensaver + 1) % 4;
            } else if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                // Instant live preview of the CRT-safe 2000s Bubble Screensaver!
                sfxPlay(SFX_CONFIRM);
                gPS5ScreensaverActive = 1;
                return;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 10;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 0; // Move down to Resolution
            }
        } else if (gPS5SubSel == 0) { // Focus is on Resolution selection line
            if (getKeyOn(KEY_LEFT)) {
                sfxPlay(SFX_CURSOR);
                if (gPS5TempVMode == 0) gPS5TempVMode = 11;
                else if (gPS5TempVMode == 11) gPS5TempVMode = 10;
                else if (gPS5TempVMode == 10) gPS5TempVMode = 3;
                else gPS5TempVMode = 0;
            }
            if (getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                if (gPS5TempVMode == 0) gPS5TempVMode = 3;
                else if (gPS5TempVMode == 3) gPS5TempVMode = 10;
                else if (gPS5TempVMode == 10) gPS5TempVMode = 11;
                else gPS5TempVMode = 0;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CONFIRM);
                if (gVMode != gPS5TempVMode) {
                    if (!guiConfirmVideoModeChange())
                        return;

                    int oldMode = gVMode;
                    gVMode = gPS5TempVMode;
                    applyConfig(-1, -1, 0); // Apply explicitly when CROSS is pressed!
                    
                    extern int guiConfirmVideoMode(void);
                    if (guiConfirmVideoMode() == 0) {
                        // Revert back on cancel/timeout
                        gVMode = oldMode;
                        gPS5TempVMode = oldMode;
                        applyConfig(-1, -1, 0);
                    } else {
                        // User confirmed, save!
                        extern int gPS5SavedVMode;
                        gPS5SavedVMode = gVMode;
                        saveConfig(CONFIG_OPL, 0);
                    }
                }
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 11; // Move up to Bubble Screensaver
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 1; // Move down to Select Button
            }
        } else if (gPS5SubSel == 1) { // Focus is on Select Button
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempSelectButton = gPS5TempSelectButton == KEY_CIRCLE ? KEY_CROSS : KEY_CIRCLE;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 0;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 2;
            }
        } else if (gPS5SubSel == 2) { // Focus is on UI Sound
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempUISound = !gPS5TempUISound; // Toggle On/Off
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 1;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 3;
            }
        } else if (gPS5SubSel == 3) { // Focus is on Show Cover Images
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempShowCoverImages = !gPS5TempShowCoverImages;
                gPS5ShowCoverImages = gPS5TempShowCoverImages;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 2;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 4;
            }
        } else if (gPS5SubSel == 4) { // Focus is on Show Games Logo
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempShowGamesLogo = !gPS5TempShowGamesLogo;
                gPS5ShowGamesLogo = gPS5TempShowGamesLogo;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 3;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 5;
            }
        } else if (gPS5SubSel == 5) { // Focus is on Sorting Games
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempSortMode = !gPS5TempSortMode;
                gPS5SortMode = gPS5TempSortMode;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 4;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 6;
            }
        } else if (gPS5SubSel == 6) { // Focus is on Controller
            if (getKeyOn(KEY_LEFT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempControllerType = gPS5TempControllerType > 0 ? gPS5TempControllerType - 1 : 3;
            }
            if (getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempControllerType = gPS5TempControllerType < 3 ? gPS5TempControllerType + 1 : 0;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                int i;
                u8 raw[72];
                sfxPlay(SFX_CONFIRM);
                gPS5ControllerLogVisible = 1;
                gPS5ControllerLogStep = 0;
                gPS5ControllerLogCaptured = 0;
                gPS5ControllerLogNavTestEnabled = 0;
                gPS5ControllerLogBridgePadData = 0;
                for (i = 0; i < 20; i++)
                    gPS5ControllerLogLines[i][0] = '\0';
                snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Cross: capture  Square: save  Triangle: nav test  Circle: close");
                ps5ReadControllerRaw(raw);
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 5;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 9;
            }
        } else if (gPS5SubSel == 9) { // Focus is on Advanced Settings (Native PS2 Loader Page)
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 6;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 7;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                extern int gPS5SettingsPage;
                sfxPlay(SFX_CONFIRM);
                gPS5SettingsPage = 2;
                gPS5AdvSettingsSel = 0;
            }
        } else if (gPS5SubSel == 7) { // Focus is on Game Covers
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 8;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 10;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 9;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CONFIRM);
                gPS5CoverDownloadMode = PS5_COVER_DOWNLOAD_MISSING;
                gPS5CoverDownloadStatus = PS5_COVER_DOWNLOAD_PROMPT;
            }
        } else if (gPS5SubSel == 8) { // Focus is on SMB Settings
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 7;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 10;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = 9;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                extern int gPS5SettingsPage;
                sfxPlay(SFX_CONFIRM);
                gPS5SettingsPage = 1;
                gPS5SmbSettingsSel = 0;
            }
        }
        if (getKeyOn(KEY_START)) {
            extern int gPS5SettingsPage;
            sfxPlay(SFX_CONFIRM);
            gPS5SettingsPage = 2;
            gPS5AdvSettingsSel = 0;
        }
        return;
    }

    if (!mainMenu)
        return;

    if (!mainMenuCurrent)
        mainMenuCurrent = mainMenu;

    if (getKey(KEY_UP)) {
        sfxPlay(SFX_CURSOR);
        if (mainMenuCurrent->prev)
            mainMenuCurrent = mainMenuCurrent->prev;
        else // rewind to the last item
            while (mainMenuCurrent->next)
                mainMenuCurrent = mainMenuCurrent->next;
    }

    if (getKey(KEY_DOWN)) {
        sfxPlay(SFX_CURSOR);
        if (mainMenuCurrent->next)
            mainMenuCurrent = mainMenuCurrent->next;
        else
            mainMenuCurrent = mainMenu;
    }

    if (getKeyOn(gSelectButton)) {
        // execute the item via looking at the id of it
        int id = mainMenuCurrent->item.id;

        sfxPlay(SFX_CONFIRM);

        if (id == MENU_SETTINGS) {
            if (menuCheckParentalLock() == 0)
                guiShowConfig();
        } else if (id == MENU_GFX_SETTINGS) {
            if (menuCheckParentalLock() == 0)
                guiShowUIConfig();
        } else if (id == MENU_AUDIO_SETTINGS) {
            if (menuCheckParentalLock() == 0)
                guiShowAudioConfig();
        } else if (id == MENU_CONTROLLER_SETTINGS) {
            if (menuCheckParentalLock() == 0)
                guiShowControllerConfig();
        } else if (id == MENU_OSD_LANGUAGE_SETTINGS) {
            if (menuCheckParentalLock() == 0)
                guiGameShowOSDLanguageConfig(1);
        } else if (id == MENU_PARENTAL_LOCK) {
            if (menuCheckParentalLock() == 0)
                guiShowParentalLockConfig();
        } else if (id == MENU_NET_CONFIG) {
            if (menuCheckParentalLock() == 0)
                guiShowNetConfig();
        } else if (id == MENU_NET_UPDATE) {
            if (menuCheckParentalLock() == 0)
                guiShowNetCompatUpdate();
        } else if (id == MENU_START_NBD) {
            if (menuCheckParentalLock() == 0)
                handleLwnbdSrv();
        } else if (id == MENU_ABOUT) {
            guiShowAbout();
        } else if (id == MENU_SAVE_CHANGES) {
            if (menuCheckParentalLock() == 0) {
                guiGameSaveOSDLanguageGlobalConfig(configGetByType(CONFIG_GAME));
#ifdef PADEMU
                guiGameSavePadEmuGlobalConfig(configGetByType(CONFIG_GAME));
                guiGameSavePadMacroGlobalConfig(configGetByType(CONFIG_GAME));
#endif
                saveConfig(CONFIG_OPL | CONFIG_NETWORK | CONFIG_GAME, 1);
                menuSetParentalLockCheckState(1); // Re-enable parental lock check.
            }
        } else if (id == MENU_EXIT) {
            if (guiMsgBox(_l(_STR_CONFIRMATION_EXIT), 1, NULL))
                sysExecExit();
        } else if (id == MENU_POWER_OFF) {
            if (guiMsgBox(_l(_STR_CONFIRMATION_POFF), 1, NULL))
                sysPowerOff();
        }

        // so the exit press wont propagate twice
        readPads();
    }

    if (getKeyOn(KEY_START) || getKeyOn(gSelectButton == KEY_CIRCLE ? KEY_CROSS : KEY_CIRCLE)) {
        sfxPlay(SFX_CANCEL);
        guiSwitchScreen(GUI_SCREEN_MAIN);
    }
}

static void menuRenderElements(theme_element_t *elem)
{
    // selected_item can't be NULL here as we only allow to switch to "Main" rendering when there is at least one device activated
    _menuRequestConfig();

    WaitSema(menuSemaId);

    while (elem) {
        if (elem->drawElem) {
            if (gPS5Mode) {
                if (elem->type == ELEM_TYPE_BACKGROUND || elem->type == ELEM_TYPE_ITEMS_LIST) {
                    elem->drawElem(selected_item, selected_item->item->current, itemConfig, elem);
                }
            } else {
                elem->drawElem(selected_item, selected_item->item->current, itemConfig, elem);
            }
        }

        elem = elem->next;
    }
    SignalSema(menuSemaId);
}

void menuRenderMain(void)
{
    item_list_t *list = selected_item->item->userdata;

    if (list->mode == APP_MODE) {
        menuRenderElements(gTheme->appsMainElems.first);
        gTheme->itemsList = gTheme->appsItemsList;
    } else {
        menuRenderElements(gTheme->mainElems.first);
        gTheme->itemsList = gTheme->gamesItemsList;
    }
}

void menuHandleInputMain()
{
    if (gPS5Mode) {
        extern int gVMode;
        extern int gPS5TempVMode;
        extern int gPS5UISound;
        extern int gPS5ShowCoverImages;
        extern int gPS5ShowGamesLogo;
        extern int gPS5SortMode;
        if (ps5HandleSmbDialogInput()) {
            return;
        }
        if (ps5HandleSmbCheckDialogInput()) {
            return;
        }
        if (ps5SmbConsumeInputWhileBusy())
            return;
        if (gPS5ActiveTab == 3 && gPS5FilesBusy)
            return;
        if (gPS5ActiveTab == 2 && gPS5StoreOpen) {
            if (gPS5StoreBusy || gPS5StoreState == 1) {
                if (getKeyOn(KEY_CIRCLE)) {
                    sfxPlay(SFX_CANCEL);
                    gPS5StoreCancel = 1;
                }
                return;
            }
            if (gPS5StoreState == 2 || gPS5StoreState == 3) {
                if (getKeyOn(KEY_CIRCLE) || getKeyOn(KEY_CROSS)) {
                    sfxPlay(SFX_CONFIRM);
                    gPS5StoreState = 0;
                }
                return;
            }
            setButtonDelay(KEY_UP, 120);
            setButtonDelay(KEY_DOWN, 120);
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5StoreSelected = gPS5StoreSelected > 0 ? gPS5StoreSelected - 1 : PS5_STORE_CATALOG_COUNT - 1;
            } else if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5StoreSelected = (gPS5StoreSelected + 1) % PS5_STORE_CATALOG_COUNT;
            } else if (getKeyOn(KEY_CROSS)) {
                sfxPlay(SFX_CONFIRM);
                ps5StoreStartDownload(gPS5StoreSelected);
            } else if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CANCEL);
                ps5StoreClose();
            }
            return;
        }
        if (getKeyOn(KEY_L1)) {
            sfxPlay(SFX_CURSOR);
            if (gPS5ActiveTab == 1) {
                extern int gPS5SettingsPage;
                gPS5SettingsPage = 0;
                if (gVMode != gPS5SavedVMode) {
                    gVMode = gPS5SavedVMode;
                    applyConfig(-1, -1, 0);
                }
                gPS5UISound = gPS5SavedUISound;
                gPS5ShowCoverImages = gPS5SavedShowCoverImages;
                gPS5ShowGamesLogo = gPS5SavedShowGamesLogo;
                gPS5SortMode = gPS5SavedSortMode;
                gPS5TempVMode = gPS5SavedVMode;
                gPS5TempUISound = gPS5SavedUISound;
                gPS5TempShowCoverImages = gPS5SavedShowCoverImages;
                gPS5TempShowGamesLogo = gPS5SavedShowGamesLogo;
                gPS5TempSortMode = gPS5SavedSortMode;
                gPS5ActiveTab = 3; // Settings -> Files
                ps5QueueFilesScan(0);
                return;
            }
            if (gPS5ActiveTab == 3) {
                gPS5FilesActionMenuOpen = 0;
                gPS5FilesConfirmOpen = 0;
                gPS5ActiveTab = 2; // Files -> Apps
                ps5QueueAppsScan(0);
                return;
            }
            gPS5ActiveTab = 0; // Apps -> Games
            return;
        } else if (getKeyOn(KEY_R1)) {
            sfxPlay(SFX_CURSOR);
            if (gPS5ActiveTab == 0) {
                gPS5ActiveTab = 2; // Games -> Apps
                ps5QueueAppsScan(0);
                return;
            }
            if (gPS5ActiveTab == 2) {
                gPS5ActiveTab = 3; // Apps -> Files
                ps5QueueFilesScan(0);
                return;
            }
            if (gPS5ActiveTab == 3) {
                extern int gPS5SubSel;
                gPS5FilesActionMenuOpen = 0;
                gPS5FilesConfirmOpen = 0;
                gPS5SavedVMode = gVMode; // Backup current resolution when switching to settings
                gPS5TempVMode = gVMode;
                gPS5SavedUISound = gPS5UISound;
                gPS5TempUISound = gPS5UISound;
                gPS5SavedShowCoverImages = gPS5ShowCoverImages;
                gPS5TempShowCoverImages = gPS5ShowCoverImages;
                gPS5SavedShowGamesLogo = gPS5ShowGamesLogo;
                gPS5TempShowGamesLogo = gPS5ShowGamesLogo;
                gPS5SavedSortMode = gPS5SortMode;
                gPS5TempSortMode = gPS5SortMode;
                ps5CopySmbSettingsToTemp();
                {
                    extern int gPS5SettingsPage;
                    gPS5SettingsPage = 0;
                }
                gPS5SubSel = 7;
                gPS5ActiveTab = 1; // Files -> Settings
                if (!menuGetMainMenuCurrent()) {
                    menuSetMainMenuCurrent(menuGetMainMenu());
                }
                return;
            }
            return;
        }

        if (gPS5ActiveTab == 0 && gETHStartMode != START_MODE_DISABLED && gPS5SmbPromptState == 0 && ps5CanStartSmbLoad()) {
            item_list_t *eth = ethGetObject(0);
            if (eth != NULL && (!eth->enabled || gNetworkStartup != 0)) {
                ps5QueueSmbLoad();
            }
        }

        if (gPS5ActiveTab == 1) {
            menuHandleInputMenu();
            return;
        }

        if (gPS5ActiveTab == 3) {
            ps5HandleFilesTabInput();
            return;
        }

        if (gPS5ActiveTab == 2) {
            if (!gPS5AppsScanned && !gPS5AppsLoading)
                ps5QueueAppsScan(0);

            setButtonDelay(KEY_UP, 120);
            setButtonDelay(KEY_DOWN, 120);

            if (getKey(KEY_UP)) {
                if (gPS5AppsItemCount > 0) {
                    sfxPlay(SFX_CURSOR);
                    gPS5AppsSelected = gPS5AppsSelected > 0 ? gPS5AppsSelected - 1 : gPS5AppsItemCount - 1;
                }
            } else if (getKey(KEY_DOWN)) {
                if (gPS5AppsItemCount > 0) {
                    sfxPlay(SFX_CURSOR);
                    gPS5AppsSelected = gPS5AppsSelected + 1 < gPS5AppsItemCount ? gPS5AppsSelected + 1 : 0;
                }
            } else if (getKeyOn(KEY_TRIANGLE)) {
                if (ps5StoreIsSmbReady()) {
                    sfxPlay(SFX_CONFIRM);
                    ps5StoreOpen();
                } else {
                    sfxPlay(SFX_MESSAGE);
                    ps5AppsSetToast("Homebrew Store disabled: SMB not connected");
                }
            } else if (getKeyOn(KEY_SQUARE)) {
                if (!gPS5AppsLoading) {
                    sfxPlay(SFX_CONFIRM);
                    ps5QueueAppsScan(1);
                } else {
                    sfxPlay(SFX_MESSAGE);
                }
            } else if (getKeyOn(KEY_CROSS)) {
                if (gPS5AppsItemCount > 0 && !gPS5AppsLoading) {
                    sfxPlay(SFX_CONFIRM);
                    ps5LaunchSelectedApp();
                } else {
                    sfxPlay(SFX_MESSAGE);
                }
            }
            return;
        }

        {
            int heldDirection = getKeyPressed(KEY_LEFT) ? -1 : (getKeyPressed(KEY_RIGHT) ? 1 : 0);
            int repeatDelay = PS5_CAROUSEL_REPEAT_DELAY;

            if (heldDirection == 0) {
                ps5CarouselHoldDirection = 0;
                ps5CarouselHoldStarted = 0;
            } else {
                clock_t now = clock();

                if (heldDirection != ps5CarouselHoldDirection) {
                    ps5CarouselHoldDirection = heldDirection;
                    ps5CarouselHoldStarted = now;
                } else if (now - ps5CarouselHoldStarted >= 5 * CLOCKS_PER_SEC) {
                    repeatDelay = PS5_CAROUSEL_REPEAT_DELAY_FAST;
                }
            }

            setButtonDelay(KEY_LEFT, repeatDelay);
            setButtonDelay(KEY_RIGHT, repeatDelay);
        }
        if (getKey(KEY_LEFT)) {
            ps5MenuMoveGame(-1);
        } else if (getKey(KEY_RIGHT)) {
            ps5MenuMoveGame(1);
        } else if (getKey(KEY_UP)) {
            extern void ps5MoveAlphabetGame(int direction);
            sfxPlay(SFX_CURSOR);
            gPS5CarouselNavInterrupt = 4;
            ps5MoveAlphabetGame(-1);
        } else if (getKey(KEY_DOWN)) {
            extern void ps5MoveAlphabetGame(int direction);
            sfxPlay(SFX_CURSOR);
            gPS5CarouselNavInterrupt = 4;
            ps5MoveAlphabetGame(1);
        }
    } else {
        if (getKey(KEY_LEFT)) {
            menuPrevH();
        } else if (getKey(KEY_RIGHT)) {
            menuNextH();
        } else if (getKey(KEY_UP)) {
            menuPrevV();
        } else if (getKey(KEY_DOWN)) {
            menuNextV();
        }
    }
    if (getKeyOn(KEY_CROSS)) {
        if (gPS5Mode && gPS5ActiveTab == 0 && ps5MenuGetActionGame() == NULL) {
            sfxPlay(SFX_MESSAGE);
        } else if (selected_item && selected_item->item && selected_item->item->execCross) {
            selected_item->item->execCross(selected_item->item);
        }
    } else if (getKeyOn(KEY_TRIANGLE)) {
        if (gPS5Mode && gPS5ActiveTab == 0 && ps5MenuGetActionGame() == NULL) {
            sfxPlay(SFX_MESSAGE);
        } else if (selected_item && selected_item->item && selected_item->item->execTriangle) {
            selected_item->item->execTriangle(selected_item->item);
        }
    } else if (getKeyOn(KEY_CIRCLE)) {
        if (selected_item && selected_item->item && selected_item->item->execCircle)
            selected_item->item->execCircle(selected_item->item);
    } else if (getKeyOn(KEY_SQUARE)) {
        if (gPS5Mode) {
            extern int gPS5ActiveTab;
            if (gPS5ActiveTab == 0) {
                extern unsigned int gPS5RefreshBusyFrame;
                extern int guiFrameId;
                if (gETHStartMode != START_MODE_DISABLED) {
                    if (ps5SmbRefreshIsBusy() || bdmIsDeviceLoading() || ioHasPendingRequests() || (gPS5RefreshBusyFrame && guiFrameId - (int)gPS5RefreshBusyFrame < 120) || (gPS5SmbManualRefreshFrame && guiFrameId - (int)gPS5SmbManualRefreshFrame < 120)) {
                        sfxPlay(SFX_MESSAGE);
                    } else {
                        sfxPlay(SFX_CONFIRM);
                        gPS5RefreshBusyFrame = guiFrameId;
                        if (!ps5SmbKnownLinkDown()) {
                            oplRefreshMergedGameList();
                            gPS5SmbManualRefreshFrame = guiFrameId;
                            gPS5SmbAutoStartFrame = guiFrameId;
                            gPS5SmbPromptState = 0;
                            ps5QueueSmbLoad();
                        } else {
                            ps5RetryMissingCoverCache();
                            gPS5SmbPromptState = 1;
                            gPS5SmbLoadStatus = 0;
                            gPS5SmbRefreshQueued = 0;
                            gPS5SmbHadGamesBeforeLoad = 0;
                            gPS5SmbUiLoading = 0;
                        }
                    }
                } else {
                    if (bdmIsDeviceLoading() || ioHasPendingRequests() || (gPS5RefreshBusyFrame && guiFrameId - (int)gPS5RefreshBusyFrame < 120)) {
                        sfxPlay(SFX_MESSAGE);
                    } else {
                        sfxPlay(SFX_CONFIRM);
                        gPS5RefreshBusyFrame = guiFrameId;
                        oplRefreshMergedGameList();
                    }
                }
            }
        } else {
            if (selected_item && selected_item->item && selected_item->item->execSquare)
                selected_item->item->execSquare(selected_item->item);
        }
    } else if (getKeyOn(KEY_START)) {
        if (gPS5Mode) {
            extern int gPS5SettingsPage;
            extern int gPS5TempVMode;
            extern int gPS5UISound;
            extern int gPS5ShowCoverImages;
            extern int gPS5ShowGamesLogo;
            extern int gPS5SortMode;
            sfxPlay(SFX_CONFIRM);
            gPS5SavedVMode = gVMode;
            gPS5TempVMode = gVMode;
            gPS5SavedUISound = gPS5UISound;
            gPS5TempUISound = gPS5UISound;
            gPS5SavedShowCoverImages = gPS5ShowCoverImages;
            gPS5TempShowCoverImages = gPS5ShowCoverImages;
            gPS5SavedShowGamesLogo = gPS5ShowGamesLogo;
            gPS5TempShowGamesLogo = gPS5ShowGamesLogo;
            gPS5SavedSortMode = gPS5SortMode;
            gPS5TempSortMode = gPS5SortMode;
            ps5CopySmbSettingsToTemp();
            gPS5ActiveTab = 1;
            gPS5SettingsPage = 2;
            gPS5AdvSettingsSel = 0;
        } else {
            // reinit main menu - show/hide items valid in the active context
            menuInitMainMenu();
            guiSwitchScreen(GUI_SCREEN_MENU);
        }
    } else if (getKeyOn(KEY_SELECT)) {
        if (!gPS5Mode && selected_item && selected_item->item && selected_item->item->refresh)
            selected_item->item->refresh(selected_item->item);
    } else if (getKey(KEY_L1)) {
        menuPrevPage();
    } else if (getKey(KEY_R1)) {
        menuNextPage();
    }

    // Last Played Auto Start
    if (!gPS5Mode && RemainSecs < 0) {
        DisableCron = 1; // Disable Counter
        if (gSelectButton == KEY_CIRCLE)
            selected_item->item->execCircle(selected_item->item);
        else
            selected_item->item->execCross(selected_item->item);
    }
}

void menuRenderInfo(void)
{
    item_list_t *list = selected_item->item->userdata;

    if (list->mode == APP_MODE) {
        menuRenderElements(gTheme->appsInfoElems.first);
        gTheme->itemsList = gTheme->appsItemsList;
    } else {
        menuRenderElements(gTheme->infoElems.first);
        gTheme->itemsList = gTheme->gamesItemsList;
    }
}

void menuHandleInputInfo()
{
    if (getKeyOn(KEY_CROSS)) {
        if (gSelectButton == KEY_CIRCLE)
            guiSwitchScreen(GUI_SCREEN_MAIN);
        else
            selected_item->item->execCross(selected_item->item);
    } else if (getKey(KEY_UP)) {
        menuPrevV();
    } else if (getKey(KEY_DOWN)) {
        menuNextV();
    } else if (getKeyOn(KEY_CIRCLE)) {
        if (gSelectButton == KEY_CROSS)
            guiSwitchScreen(GUI_SCREEN_MAIN);
        else
            selected_item->item->execCircle(selected_item->item);
    } else if (getKey(KEY_L1)) {
        menuPrevPage();
    } else if (getKey(KEY_R1)) {
        menuNextPage();
    }
}

static const char *ps5GameOptionValue(int menuID, char *buffer, int size)
{
    if (menuID >= GAME_PS5_MODE_BASE && menuID < GAME_PS5_MODE_BASE + COMPAT_MODE_COUNT) {
        snprintf(buffer, size, "%s", (ps5GameCompatMode & (1 << (menuID - GAME_PS5_MODE_BASE))) ? "On" : "Off");
        return buffer;
    }

    switch (menuID) {
        case GAME_PS5_GSM_RESOLUTION:
            if (ps5GameGSMResolution < 0 || ps5GameGSMResolution >= PS5_GAME_RESOLUTION_COUNT)
                ps5GameGSMResolution = 0;
            snprintf(buffer, size, "%s", ps5GameResolutionNames[ps5GameGSMResolution]);
            break;
        case GAME_PS5_VMC_MODE:
            if (ps5GameVMCMode == 1)
                snprintf(buffer, size, "Generic (8MB)");
            else if (ps5GameVMCMode == 2)
                snprintf(buffer, size, "Game VMC (8MB)");
            else
                snprintf(buffer, size, "Off (Real MC)");
            break;
        case GAME_PS5_CHEAT_MODE:
            if (ps5GameCheatMode == 1)
                snprintf(buffer, size, "Off");
            else if (ps5GameCheatMode == 2)
                snprintf(buffer, size, "Auto-Enable");
            else if (ps5GameCheatMode == 3)
                snprintf(buffer, size, "Select Cheats");
            else
                snprintf(buffer, size, "Global");
            break;
        case GAME_PS5_PADEMU_MODE:
            if (ps5GamePadEmuMode == 1)
                snprintf(buffer, size, "Off (DS2)");
            else if (ps5GamePadEmuMode == 2)
                snprintf(buffer, size, "USB (PS3/4/Xbox)");
            else if (ps5GamePadEmuMode == 3)
                snprintf(buffer, size, "Bluetooth");
            else
                snprintf(buffer, size, "Global");
            break;
        default:
            buffer[0] = '\0';
            break;
    }

    return buffer;
}

static int ps5ResolveCachedGameOptionSource(item_list_t **support, int *sourceId)
{
    item_list_t *cachedSupport = itemConfigSupport;
    const char *startup;
    int count, i;

    if (cachedSupport == NULL || !cachedSupport->enabled || sourceId == NULL || support == NULL || cachedSupport->itemGetCount == NULL)
        return 0;

    count = cachedSupport->itemGetCount(cachedSupport);
    if (itemConfigSourceId >= 0 && itemConfigSourceId < count) {
        startup = cachedSupport->itemGetStartup != NULL ? cachedSupport->itemGetStartup(cachedSupport, itemConfigSourceId) : NULL;
        if (itemConfigStartup[0] == '\0' || (startup != NULL && strcmp(startup, itemConfigStartup) == 0)) {
            *support = cachedSupport;
            *sourceId = itemConfigSourceId;
            return 1;
        }
    }

    if (itemConfigStartup[0] == '\0' || cachedSupport->itemGetStartup == NULL)
        return 0;

    for (i = 0; i < count; i++) {
        startup = cachedSupport->itemGetStartup(cachedSupport, i);
        if (startup != NULL && strcmp(startup, itemConfigStartup) == 0) {
            itemConfigSourceId = i;
            *support = cachedSupport;
            *sourceId = i;
            return 1;
        }
    }

    return 0;
}

static int ps5GameOptionsSourceIsAvailable(void)
{
    int sourceId;
    item_list_t *sourceSupport;
    opl_io_module_t *sourceModule;
    int encodedItem;

    if (itemConfigSupport != NULL && itemConfigSourceId >= 0) {
        if (!ps5ResolveCachedGameOptionSource(&sourceSupport, &sourceId))
            return 0;
        encodedItem = 1;
    } else {
        if (selected_item == NULL || selected_item->item == NULL || selected_item->item->current == NULL)
            return 0;

        if (selected_item->item->visible == 0)
            return 0;

        sourceId = selected_item->item->current->item.id;
        encodedItem = oplIsGameItemIdEncoded(sourceId);
        sourceSupport = selected_item->item->userdata;
        if (sourceSupport == NULL || sourceId < 0)
            return 0;

        if (!oplResolveGameItem(sourceId, sourceSupport, &sourceSupport, &sourceId))
            return 0;
    }
    if (sourceSupport == NULL || sourceId < 0)
        return 0;

    sourceModule = (opl_io_module_t *)sourceSupport->owner;
    if (sourceModule == NULL)
        return 0;

    if (!encodedItem && sourceModule->menuItem.visible == 0)
        return 0;

    if (sourceSupport->itemGetCount && sourceId >= sourceSupport->itemGetCount(sourceSupport))
        return 0;

    return 1;
}

void menuRenderGameMenu()
{
    extern int gPS5Mode;

    if (gPS5Mode) {
        submenu_list_t *it;
        int count = 0, selected = 0, index = 0;
        int ps5Width, ps5Height;
        char value[64];
        int labelX, listY, rowW, footerY;
        int rowStep = 40;
        int panelTop = 98;
        int panelBottom = 402;
        int listTop = 124;
        int listBottom = 376;
        int listScrollOffset = 0;
        int focusY = 0;
        u64 footerColor = AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80);
        u64 focusedColor = AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80);
        u64 rowColor = AERO_FONT_RGBA(0x0B, 0x3B, 0x6A, 0x80);
        u64 valIdleColor = AERO_FONT_RGBA(0x10, 0x64, 0x9E, 0x80);
        u64 onIdleColor = AERO_FONT_RGBA(0x0E, 0x84, 0x66, 0x80);
        int semiBoldFont = thmGetPS5SemiBoldFont();
        int regFont = thmGetPS5RegFont();
        int smallFont = thmGetPS5SmallFont();

        rmGetScreenExtents(&ps5Width, &ps5Height);
        labelX = 62;
        listY = listTop;
        rowW = ps5Width - labelX - 62;
        footerY = ps5Height - 47;

        thmDrawAeroBackground();

        if (!ps5GameOptionsSourceIsAvailable()) {
            extern int gPS5ActiveTab;
            gPS5ActiveTab = 0;
            gameMenuCurrent = gameMenu;
            guiSwitchScreen(GUI_SCREEN_MAIN);
            return;
        }

        if (!gameMenu || selected_item->item->current == NULL)
            return;

        if (!gameMenuCurrent)
            gameMenuCurrent = gameMenu;

        for (it = gameMenu; it; it = it->next, count++) {
            if (it == gameMenuCurrent)
                selected = index;
            index++;
        }

        focusY = listTop + (selected * rowStep);
        if (focusY > listBottom)
            listScrollOffset = focusY - listBottom;
        else if (focusY < listTop)
            listScrollOffset = focusY - listTop;
        listY -= listScrollOffset;

        // Top Frosted Aero Game Header Card
        thmDrawAeroGlassPanel(34, 22, ps5Width - 68, 66, 15,
                              GS_SETREG_RGBA(0xEA, 0xFA, 0xFF, 0x70),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7E), 0x38);
        {
            const char *gameTitle = submenuItemGetText(&selected_item->item->current->item);
            char fittedTitle[96];
            int artW = 46;
            int artH = 46;
            int artX = 48;
            int artY = 32;
            int titleX = artX + artW + 14;

            drawPS5GameHeaderArtwork(gameTitle, artX, artY, artW, artH);
            strncpy(fittedTitle, gameTitle, sizeof(fittedTitle) - 1);
            fittedTitle[sizeof(fittedTitle) - 1] = '\0';
            fntFitString(thmGetPS5HeaderFont(), fittedTitle, ps5Width - titleX - 54);
            fntRenderString(thmGetPS5HeaderFont(), titleX, 29, ALIGN_LEFT, 0, 0, fittedTitle, AERO_FONT_RGBA(0x06, 0x2F, 0x5A, 0x80));
            fntRenderString(smallFont, titleX, 60, ALIGN_LEFT, 0, 0, "Game Options", AERO_FONT_RGBA(0x0E, 0x62, 0x9C, 0x80));
        }

        // Frosted Aero Options List Container
        thmDrawAeroGlassPanel(34, panelTop, ps5Width - 68, panelBottom - panelTop, 16,
                              GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x68),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x30);

        for (index = 0, it = gameMenu; it != NULL; it = it->next, index++) {
            int y = listY + (index * rowStep);
            int focused = (index == selected);
            int rowFont = focused ? semiBoldFont : regFont;
            char valWrap[80];
            int isOn = 0;

            if (y < panelTop + 20 || y > panelBottom - 20)
                continue;

            ps5GameOptionValue(it->item.id, value, sizeof(value));
            if (strcmp(value, "On") == 0 ||
                (it->item.id == GAME_PS5_GSM_RESOLUTION && ps5GameGSMResolution > 0) ||
                (it->item.id == GAME_PS5_VMC_MODE && ps5GameVMCMode > 0) ||
                (it->item.id == GAME_PS5_CHEAT_MODE && ps5GameCheatMode >= 2) ||
                (it->item.id == GAME_PS5_PADEMU_MODE && ps5GamePadEmuMode >= 2))
                isOn = 1;

            if (focused)
                thmDrawAeroPill(48, y - 16, ps5Width - 96, 32, 1);

            fntRenderString(rowFont, labelX, y, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, submenuItemGetText(&it->item),
                            focused ? focusedColor : rowColor);
            snprintf(valWrap, sizeof(valWrap), "< %s >", value);
            fntRenderString(rowFont, labelX + rowW, y, ALIGN_RIGHT | ALIGN_VCENTER, 0, 0, valWrap,
                            focused ? focusedColor : (isOn ? onIdleColor : valIdleColor));
        }

        // Bottom Frosted Aero Footer Dock
        thmDrawAeroGlassPanel(34, ps5Height - 66, ps5Width - 68, 38, 14,
                              GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x6E),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x34);
        {
            int nextX = drawPS5GameIconAndText(CROSS_ICON, "Play", semiBoldFont, 54, footerY, footerColor);
            drawPS5GameIconAndText(SQUARE_ICON, "Save", semiBoldFont, nextX + 26, footerY, footerColor);
            drawPS5GameRightIconAndText(CIRCLE_ICON, "Close", semiBoldFont, ps5Width - 54, footerY, footerColor);
        }
        return;
    }

    guiDrawBGPlasma();

    if (!gameMenu)
        return;

    // If the device menu that has the selected game suddenly goes invisible (device was removed), switch
    // back to the game list menu.
    if (selected_item->item->visible == 0) {
        guiSwitchScreen(GUI_SCREEN_MAIN);
        return;
    }

    // If we enter the game settings menu and there's no selected item bail out. I'm not entirely sure how we get into
    // this state but it seems to happen on some consoles when transitioning from the game settings menu back to the game
    // list menu.
    if (selected_item->item->current == NULL)
        return;

    // draw the animated menu
    if (!gameMenuCurrent)
        gameMenuCurrent = gameMenu;

    submenu_list_t *it = gameMenu;

    // calculate the number of items
    int count = 0;
    int sitem = 0;
    for (; it; count++, it = it->next) {
        if (it == gameMenuCurrent)
            sitem = count;
    }

    int spacing = 25;
    int y = (gTheme->usedHeight >> 1) - (spacing * (count >> 1));
    int cp = 0; // current position

    // game title
    fntRenderString(gTheme->fonts[0], 320, 20, ALIGN_CENTER, 0, 0, selected_item->item->current->item.text, gTheme->selTextColor);

    // config source
    char *cfgSource = gameConfigSource();
    fntRenderString(gTheme->fonts[0], 320, 40, ALIGN_CENTER, 0, 0, cfgSource, gTheme->textColor);

    // settings list
    for (it = gameMenu; it; it = it->next, cp++) {
        // render, advance
        fntRenderString(gTheme->fonts[0], 320, y, ALIGN_CENTER, 0, 0, submenuItemGetText(&it->item), (cp == sitem) ? gTheme->selTextColor : gTheme->textColor);
        y += spacing;
        if (cp == (GAME_SAVE_CHANGES - 1) || cp == (GAME_REMOVE_CHANGES - 1))
            y += spacing / 2;
    }

    // hints
    guiDrawSubMenuHints();
}

static void ps5GameOptionChange(int menuID, int direction)
{
    if (menuID >= GAME_PS5_MODE_BASE && menuID < GAME_PS5_MODE_BASE + COMPAT_MODE_COUNT) {
        ps5GameCompatMode ^= (1 << (menuID - GAME_PS5_MODE_BASE));
        return;
    }

    switch (menuID) {
        case GAME_PS5_GSM_RESOLUTION:
            ps5GameGSMResolution += direction;
            if (ps5GameGSMResolution < 0)
                ps5GameGSMResolution = PS5_GAME_RESOLUTION_COUNT - 1;
            else if (ps5GameGSMResolution >= PS5_GAME_RESOLUTION_COUNT)
                ps5GameGSMResolution = 0;
            break;
        case GAME_PS5_VMC_MODE:
            ps5GameVMCMode += direction;
            if (ps5GameVMCMode < 0)
                ps5GameVMCMode = 2;
            else if (ps5GameVMCMode > 2)
                ps5GameVMCMode = 0;
            break;
        case GAME_PS5_CHEAT_MODE:
            ps5GameCheatMode += direction;
            if (ps5GameCheatMode < 0)
                ps5GameCheatMode = 3;
            else if (ps5GameCheatMode > 3)
                ps5GameCheatMode = 0;
            break;
        case GAME_PS5_PADEMU_MODE:
            ps5GamePadEmuMode += direction;
            if (ps5GamePadEmuMode < 0)
                ps5GamePadEmuMode = 3;
            else if (ps5GamePadEmuMode > 3)
                ps5GamePadEmuMode = 0;
            break;
    }
}

void menuHandleInputGameMenu()
{
    if (!gameMenu)
        return;

    if (!gameMenuCurrent)
        gameMenuCurrent = gameMenu;

    if (gPS5Mode) {
        int menuID;
        int sourceId = selected_item->item->current != NULL ? selected_item->item->current->item.id : -1;
        item_list_t *sourceSupport = selected_item->item->userdata;

        if (!ps5GameOptionsSourceIsAvailable()) {
            extern int gPS5ActiveTab;
            gPS5ActiveTab = 0;
            gameMenuCurrent = gameMenu;
            guiSwitchScreen(GUI_SCREEN_MAIN);
            return;
        }

        if (itemConfigSupport != NULL && itemConfigSourceId >= 0) {
            if (!ps5ResolveCachedGameOptionSource(&sourceSupport, &sourceId))
                return;
        } else if (sourceSupport != NULL && sourceId >= 0) {
            if (!oplResolveGameItem(sourceId, sourceSupport, &sourceSupport, &sourceId))
                return;
        }

        if (getKey(KEY_UP)) {
            sfxPlay(SFX_CURSOR);
            if (gameMenuCurrent->prev)
                gameMenuCurrent = gameMenuCurrent->prev;
            else
                while (gameMenuCurrent->next)
                    gameMenuCurrent = gameMenuCurrent->next;
        }

        if (getKey(KEY_DOWN)) {
            sfxPlay(SFX_CURSOR);
            if (gameMenuCurrent->next)
                gameMenuCurrent = gameMenuCurrent->next;
            else
                gameMenuCurrent = gameMenu;
        }

        menuID = gameMenuCurrent->item.id;
        if (getKey(KEY_LEFT)) {
            sfxPlay(SFX_CURSOR);
            ps5GameOptionChange(menuID, -1);
        } else if (getKey(KEY_RIGHT)) {
            sfxPlay(SFX_CURSOR);
            ps5GameOptionChange(menuID, 1);
        } else if (getKeyOn(KEY_CROSS)) {
            sfxPlay(SFX_CONFIRM);
            ps5PauseAndDrainAsyncTasks();
            ps5GameOptionsEnsureVMC(sourceSupport);
            ps5GameOptionsSave(itemConfig);
            if (sourceSupport != NULL && sourceId >= 0) {
                if (!(sourceSupport->mode >= BDM_MODE && sourceSupport->mode < ETH_MODE))
                    ps5DrawLaunchLoadingTransition();
                sourceSupport->itemLaunch(sourceSupport, sourceId, itemConfig);
            }
            ps5ResumeAsyncTasks();
            readPads();
        } else if (getKeyOn(KEY_SQUARE)) {
            sfxPlay(SFX_CONFIRM);
            ps5GameOptionsEnsureVMC(sourceSupport);
            ps5GameOptionsSave(itemConfig);
            menuSaveConfig();
            guiMsgBox(_l(_STR_GAME_SETTINGS_SAVED), 0, NULL);
            ps5GameOptionsLoad(gameMenuLoadConfig(NULL));
            readPads();
        }

        if (getKeyOn(KEY_CIRCLE) || getKeyOn(KEY_START))
            guiSwitchScreen(GUI_SCREEN_MAIN);

        return;
    }

    if (getKey(KEY_UP)) {
        sfxPlay(SFX_CURSOR);
        if (gameMenuCurrent->prev)
            gameMenuCurrent = gameMenuCurrent->prev;
        else // rewind to the last item
            while (gameMenuCurrent->next)
                gameMenuCurrent = gameMenuCurrent->next;
    }

    if (getKey(KEY_DOWN)) {
        sfxPlay(SFX_CURSOR);
        if (gameMenuCurrent->next)
            gameMenuCurrent = gameMenuCurrent->next;
        else
            gameMenuCurrent = gameMenu;
    }

    if (getKeyOn(gSelectButton)) {
        // execute the item via looking at the id of it
        int menuID = gameMenuCurrent->item.id;
        int sourceId = selected_item->item->current->item.id;
        item_list_t *sourceSupport = selected_item->item->userdata;

        if (!oplResolveGameItem(sourceId, sourceSupport, &sourceSupport, &sourceId)) {
            sfxPlay(SFX_MESSAGE);
            return;
        }

        sfxPlay(SFX_CONFIRM);

        if (menuID == GAME_COMPAT_SETTINGS) {
            guiGameShowCompatConfig(sourceId, sourceSupport, itemConfig);
        } else if (menuID == GAME_CHEAT_SETTINGS) {
            guiGameShowCheatConfig();
        } else if (menuID == GAME_GSM_SETTINGS) {
            guiGameShowGSConfig();
        } else if (menuID == GAME_VMC_SETTINGS) {
            guiGameShowVMCMenu(sourceId, sourceSupport);
#ifdef PADEMU
        } else if (menuID == GAME_PADEMU_SETTINGS) {
            guiGameShowPadEmuConfig(0);
        } else if (menuID == GAME_PADMACRO_SETTINGS) {
            guiGameShowPadMacroConfig(0);
#endif
        } else if (menuID == GAME_OSD_LANGUAGE_SETTINGS) {
            guiGameShowOSDLanguageConfig(0);
        } else if (menuID == GAME_SAVE_CHANGES) {
            if (guiGameSaveConfig(itemConfig, sourceSupport))
                configSetInt(itemConfig, CONFIG_ITEM_CONFIGSOURCE, CONFIG_SOURCE_USER);
            menuSaveConfig();
            saveConfig(CONFIG_GAME, 0);
            guiMsgBox(_l(_STR_GAME_SETTINGS_SAVED), 0, NULL);
            guiGameLoadConfig(sourceSupport, gameMenuLoadConfig(NULL));
        } else if (menuID == GAME_TEST_CHANGES) {
            guiGameTestSettings(sourceId, sourceSupport, itemConfig);
        } else if (menuID == GAME_REMOVE_CHANGES) {
            if (guiGameShowRemoveSettings(itemConfig, configGetByType(CONFIG_GAME))) {
                guiGameLoadConfig(sourceSupport, gameMenuLoadConfig(NULL));
            }
        } else if (menuID == GAME_RENAME_GAME) {
            menuRenameGame(&gameMenu);
        } else if (menuID == GAME_DELETE_GAME) {
            menuDeleteGame(&gameMenu);
        }
        // so the exit press wont propagate twice
        readPads();
    }

    if (getKeyOn(KEY_START) || getKeyOn(gSelectButton == KEY_CIRCLE ? KEY_CROSS : KEY_CIRCLE)) {
        guiSwitchScreen(GUI_SCREEN_MAIN);
    }
}

void menuRenderAppMenu()
{
    guiDrawBGPlasma();

    if (!appMenu)
        return;

    // draw the animated menu
    if (!appMenuCurrent)
        appMenuCurrent = appMenu;

    submenu_list_t *it = appMenu;

    // calculate the number of items
    int count = 0;
    int sitem = 0;
    for (; it; count++, it = it->next) {
        if (it == appMenuCurrent)
            sitem = count;
    }

    int spacing = 25;
    int y = (gTheme->usedHeight >> 1) - (spacing * (count >> 1));
    int cp = 0; // current position

    // app title
    fntRenderString(gTheme->fonts[0], 320, 20, ALIGN_CENTER, 0, 0, selected_item->item->current->item.text, gTheme->selTextColor);

    for (it = appMenu; it; it = it->next, cp++) {
        // render, advance
        fntRenderString(gTheme->fonts[0], 320, y, ALIGN_CENTER, 0, 0, submenuItemGetText(&it->item), (cp == sitem) ? gTheme->selTextColor : gTheme->textColor);
        y += spacing;
    }

    // hints
    guiDrawSubMenuHints();
}

void menuHandleInputAppMenu()
{
    if (!appMenu)
        return;

    if (!appMenuCurrent)
        appMenuCurrent = appMenu;

    if (getKey(KEY_UP)) {
        sfxPlay(SFX_CURSOR);
        if (appMenuCurrent->prev)
            appMenuCurrent = appMenuCurrent->prev;
        else // rewind to the last item
            while (appMenuCurrent->next)
                appMenuCurrent = appMenuCurrent->next;
    }

    if (getKey(KEY_DOWN)) {
        sfxPlay(SFX_CURSOR);
        if (appMenuCurrent->next)
            appMenuCurrent = appMenuCurrent->next;
        else
            appMenuCurrent = appMenu;
    }

    if (getKeyOn(gSelectButton)) {
        // execute the item via looking at the id of it
        int menuID = appMenuCurrent->item.id;

        sfxPlay(SFX_CONFIRM);

        if (menuID == 0) {
            menuRenameGame(&appMenu);
        } else if (menuID == 1) {
            menuDeleteGame(&appMenu);
        }
        // so the exit press wont propagate twice
        readPads();
    }

    if (getKeyOn(KEY_START) || getKeyOn(gSelectButton == KEY_CIRCLE ? KEY_CROSS : KEY_CIRCLE)) {
        guiSwitchScreen(GUI_SCREEN_MAIN);
    }
}

submenu_list_t *menuGetMainMenu(void)
{
    return mainMenu;
}

submenu_list_t *menuGetMainMenuCurrent(void)
{
    return mainMenuCurrent;
}

void menuSetMainMenuCurrent(submenu_list_t *item)
{
    mainMenuCurrent = item;
}

menu_list_t *menuGetSelectedItem(void)
{
    return selected_item;
}
