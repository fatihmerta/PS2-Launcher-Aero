#include "include/opl.h"
#include "include/themes.h"
#include "include/util.h"
#include "include/gui.h"
#include "include/renderman.h"
#include "include/textures.h"
#include "include/ioman.h"
#include "include/fntsys.h"
#include "include/lang.h"
#include "include/pad.h"
#include "include/menusys.h"
#include "include/ps5covers.h"
#include "include/sound.h"
#include "include/bdmsupport.h"
#include "include/supportbase.h"
#include <fcntl.h>
#include <unistd.h>
#include <malloc.h>
#include <sys/types.h>
#include <dirent.h>
#include <stdio.h>
#include <kernel.h>
#include <delaythread.h>
#include "httpclient.h"
#include <stdarg.h>

#define MENU_POS_V     50
#define HINT_HEIGHT    32
#define DECORATOR_SIZE 20

extern const char conf_theme_OPL_cfg;
extern u16 size_conf_theme_OPL_cfg;

theme_t *gTheme;

static int screenWidth;
static int screenHeight;
static int guiThemeID = 0;

static int nThemes = 0;
static theme_file_t themes[THM_MAX_FILES];
static const char **guiThemesNames = NULL;

// Global data
theme_t *gTheme;



#define DISPLAY_ALWAYS  0
#define DISPLAY_DEFINED 1
#define DISPLAY_NEVER   2

#define SIZING_NONE -1
#define SIZING_CLIP 0
#define SIZING_WRAP 1

static const char *elementsType[ELEM_TYPE_COUNT] = {
    "AttributeText",
    "StaticText",
    "AttributeImage",
    "GameImage",
    "StaticImage",
    "Background",
    "MenuIcon",
    "MenuText",
    "ItemsList",
    "ItemIcon",
    "ItemCover",
    "ItemText",
    "HintText",
    "InfoHintText",
    "LoadingIcon",
    "BdmIndex",
    "GameCountText"};

// Common functions for Text ////////////////////////////////////////////////////////////////////////////////////////////////

static void endMutableText(theme_element_t *elem)
{
    mutable_text_t *mutableText = (mutable_text_t *)elem->extended;
    if (mutableText) {
        if (mutableText->value)
            free(mutableText->value);

        if (mutableText->alias)
            free(mutableText->alias);

        free(mutableText);
    }

    free(elem);
}

static mutable_text_t *initMutableText(const char *themePath, config_set_t *themeConfig, theme_t *theme, const char *name, int type, struct theme_element *elem, const char *value, const char *alias, int displayMode, int sizingMode)
{
    mutable_text_t *mutableText = (mutable_text_t *)malloc(sizeof(mutable_text_t));
    mutableText->currentConfigId = 0;
    mutableText->currentValue = NULL;
    mutableText->alias = NULL;

    char elemProp[64];

    snprintf(elemProp, sizeof(elemProp), "%s_display", name);
    configGetInt(themeConfig, elemProp, &displayMode);
    mutableText->displayMode = displayMode;

    int length = strlen(value) + 1;
    mutableText->value = (char *)malloc(length * sizeof(char));
    memcpy(mutableText->value, value, length);

    snprintf(elemProp, sizeof(elemProp), "%s_wrap", name);
    if (configGetInt(themeConfig, elemProp, &sizingMode)) {
        if (sizingMode > 0)
            sizingMode = SIZING_WRAP;
    }

    if ((elem->width != DIM_UNDEF) || (elem->height != DIM_UNDEF)) {
        if (sizingMode == SIZING_NONE)
            sizingMode = SIZING_CLIP;

        if (elem->width == DIM_UNDEF)
            elem->width = screenWidth;

        if (elem->height == DIM_UNDEF)
            elem->height = screenHeight;
    } else
        sizingMode = SIZING_NONE;
    mutableText->sizingMode = sizingMode;

    if (type == ELEM_TYPE_ATTRIBUTE_TEXT) {
        snprintf(elemProp, sizeof(elemProp), "%s_title", name);
        configGetStr(themeConfig, elemProp, &alias);
        if (!alias) {
            if (value[0] == '#')
                alias = &value[1];
            else
                alias = value;
        }

        char *temp;
        if (!strncmp(alias, "Title", 5))
            temp = _l(_STR_INFO_TITLE);
        else if (!strncmp(alias, "Genre", 5))
            temp = _l(_STR_INFO_GENRE);
        else if (!strncmp(alias, "Release", 7))
            temp = _l(_STR_INFO_RELEASE);
        else if (!strncmp(alias, "Developer", 9))
            temp = _l(_STR_INFO_DEVELOPER);
        else if (!strncmp(alias, "Size", 4))
            temp = _l(_STR_SIZE);
        else if (!strncmp(alias, "Description", 11))
            temp = _l(_STR_INFO_DESCRIPTION);
        else
            temp = (char *)alias;

        length = strlen(temp) + 1 + 2;
        mutableText->alias = (char *)calloc(length, sizeof(char));
        if (mutableText->sizingMode == SIZING_WRAP)
            snprintf(mutableText->alias, length, "%s:\n", temp);
        else
            snprintf(mutableText->alias, length, "%s: ", temp);
    } else {
        if (mutableText->sizingMode == SIZING_WRAP)
            fntFitString(elem->font, mutableText->value, elem->width);
    }

    return mutableText;
}

// StaticText ///////////////////////////////////////////////////////////////////////////////////////////////////////////////

static void drawStaticText(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    mutable_text_t *mutableText = (mutable_text_t *)elem->extended;
    if (mutableText->sizingMode == SIZING_NONE)
        fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, 0, 0, mutableText->value, elem->color);
    else
        fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, mutableText->value, elem->color);
}

static void initStaticText(const char *themePath, config_set_t *themeConfig, theme_t *theme, theme_element_t *elem, const char *name)
{
    const char *value;
    char elemProp[64];

    snprintf(elemProp, sizeof(elemProp), "%s_value", name);
    configGetStr(themeConfig, elemProp, &value);
    if (value) {
        elem->extended = initMutableText(themePath, themeConfig, theme, name, ELEM_TYPE_STATIC_TEXT, elem, value, NULL, DISPLAY_ALWAYS, SIZING_NONE);
        elem->endElem = &endMutableText;
        elem->drawElem = &drawStaticText;
    } else
        LOG("THEMES StaticText %s: NO value, elem disabled !!\n", name);
}

// GameCountText ////////////////////////////////////////////////////////////////////////////////////////////////////////////

static int getGameCount(void *support)
{
    item_list_t *list = (item_list_t *)support;
    return list->itemGetCount(list);
}

static void drawGameCountText(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    mutable_text_t *mutableText = (mutable_text_t *)elem->extended;

    if (config) {
        if (mutableText->currentConfigId != config->uid) {
            // force refresh
            mutableText->currentConfigId = config->uid;

            int count = getGameCount(menu->item->userdata);
            snprintf(mutableText->value, sizeof(char) * 60, _l(_STR_FILE_COUNT), count);
        }
    }

    fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, 0, 0, mutableText->value, elem->color);
}

static void initGameCountText(const char *themePath, config_set_t *themeConfig, theme_t *theme, theme_element_t *elem, const char *name)
{
    int length = 60;
    char *countStr = (char *)malloc(length * sizeof(char));
    memset(countStr, 0, length * sizeof(char));

    elem->extended = initMutableText(themePath, themeConfig, theme, name, ELEM_TYPE_ATTRIBUTE_TEXT, elem, countStr, NULL, DISPLAY_ALWAYS, SIZING_NONE);
    elem->endElem = &endMutableText;
    elem->drawElem = &drawGameCountText;
}

// AttributeText ////////////////////////////////////////////////////////////////////////////////////////////////////////////

static void drawAttributeText(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    mutable_text_t *mutableText = (mutable_text_t *)elem->extended;
    if (config) {
        if (mutableText->currentConfigId != config->uid) {
            // force refresh
            mutableText->currentConfigId = config->uid;
            mutableText->currentValue = NULL;
            if (configGetStr(config, mutableText->value, (const char **)&mutableText->currentValue)) {
                if (mutableText->sizingMode == SIZING_WRAP)
                    fntFitString(elem->font, mutableText->currentValue, elem->width);
            }
        }
        if (mutableText->currentValue) {
            char result[300];
            if (mutableText->displayMode == DISPLAY_NEVER) {
                if (!strncmp(mutableText->alias, _l(_STR_SIZE), strlen(_l(_STR_SIZE)))) {
                    snprintf(result, sizeof(result), "%s MiB", mutableText->currentValue);
                    if (mutableText->sizingMode == SIZING_NONE)
                        fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, 0, 0, result, elem->color);
                    else
                        fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, result, elem->color);
                } else {
                    if (mutableText->sizingMode == SIZING_NONE)
                        fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, 0, 0, mutableText->currentValue, elem->color);
                    else
                        fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, mutableText->currentValue, elem->color);
                }
            } else {
                if (!strncmp(mutableText->alias, _l(_STR_SIZE), strlen(_l(_STR_SIZE))))
                    snprintf(result, sizeof(result), "%s%s MiB", mutableText->alias, mutableText->currentValue);
                else
                    snprintf(result, sizeof(result), "%s%s", mutableText->alias, mutableText->currentValue);
                if (mutableText->sizingMode == SIZING_NONE)
                    fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, 0, 0, result, elem->color);
                else
                    fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, result, elem->color);
            }
            return;
        }
    }
    if (mutableText->displayMode == DISPLAY_ALWAYS) {
        if (mutableText->sizingMode == SIZING_NONE)
            fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, 0, 0, mutableText->alias, elem->color);
        else
            fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, mutableText->alias, elem->color);
    }
}

static void initAttributeText(const char *themePath, config_set_t *themeConfig, theme_t *theme, theme_element_t *elem, const char *name)
{
    const char *attribute;
    char elemProp[64];

    snprintf(elemProp, sizeof(elemProp), "%s_attribute", name);
    configGetStr(themeConfig, elemProp, &attribute);
    if (attribute) {
        elem->extended = initMutableText(themePath, themeConfig, theme, name, ELEM_TYPE_ATTRIBUTE_TEXT, elem, attribute, NULL, DISPLAY_ALWAYS, SIZING_NONE);
        elem->endElem = &endMutableText;
        elem->drawElem = &drawAttributeText;
    } else
        LOG("THEMES AttributeText %s: NO attribute, elem disabled !!\n", name);
}

// Common functions for Image ///////////////////////////////////////////////////////////////////////////////////////////////

static void findDuplicate(theme_element_t *first, const char *cachePattern, const char *defaultTexture, const char *overlayTexture, mutable_image_t *target)
{
    theme_element_t *elem = first;
    while (elem) {
        if ((elem->type == ELEM_TYPE_STATIC_IMAGE) || (elem->type == ELEM_TYPE_ATTRIBUTE_IMAGE) || (elem->type == ELEM_TYPE_GAME_IMAGE) || (elem->type == ELEM_TYPE_BACKGROUND)) {
            mutable_image_t *source = (mutable_image_t *)elem->extended;

            if (cachePattern && source->cache && !strcmp(cachePattern, source->cache->suffix)) {
                target->cache = source->cache;
                target->cacheLinked = 1;
                LOG("THEMES Re-using a cache for pattern %s\n", cachePattern);
            }

            if (defaultTexture && source->defaultTexture && !strcmp(defaultTexture, source->defaultTexture->name)) {
                target->defaultTexture = source->defaultTexture;
                target->defaultTextureLinked = 1;
                LOG("THEMES Re-using the default texture for %s\n", defaultTexture);
            }

            if (overlayTexture && source->overlayTexture && !strcmp(overlayTexture, source->overlayTexture->name)) {
                target->overlayTexture = source->overlayTexture;
                target->overlayTextureLinked = 1;
                LOG("THEMES Re-using the overlay texture for %s\n", overlayTexture);
            }
        }

        elem = elem->next;
    }
}

static void freeImageTexture(image_texture_t *texture)
{
    if (texture) {
        if (texture->source.Mem) {
            rmUnloadTexture(&texture->source);
            free(texture->source.Mem);
            texture->source.Mem = NULL;
        }
        if (texture->source.Clut) {
            free(texture->source.Clut);
            texture->source.Clut = NULL;
        }
        if (texture->name) {
            free(texture->name);
            texture->name = NULL;
        }
        free(texture);
    }
}

static image_texture_t *initImageTexture(const char *themePath, config_set_t *themeConfig, const char *name, const char *imgName, int isOverlay)
{
    image_texture_t *texture = (image_texture_t *)malloc(sizeof(image_texture_t));
    texture->name = NULL;

    int texId = -1;
    int result = 0;

    if (themePath) {
        char path[256];
        snprintf(path, sizeof(path), "%s%s", themePath, imgName);
        if (texDiscoverLoad(&texture->source, path, texId) >= 0)
            ;
        result = 1;
    } else {
        texId = texLookupInternalTexId(imgName);
        if (texLoadInternal(&texture->source, texId) >= 0)
            ;
        result = 1;
    }

    if (result) {
        int length = strlen(imgName) + 1;
        texture->name = (char *)malloc(length * sizeof(char));
        memcpy(texture->name, imgName, length);

        if (isOverlay) {
            int intValue;
            char elemProp[64];
            snprintf(elemProp, sizeof(elemProp), "%s_overlay_ulx", name);
            if (configGetInt(themeConfig, elemProp, &intValue))
                texture->upperLeft_x = intValue;
            snprintf(elemProp, sizeof(elemProp), "%s_overlay_uly", name);
            if (configGetInt(themeConfig, elemProp, &intValue))
                texture->upperLeft_y = intValue;
            snprintf(elemProp, sizeof(elemProp), "%s_overlay_urx", name);
            if (configGetInt(themeConfig, elemProp, &intValue))
                texture->upperRight_x = intValue;
            snprintf(elemProp, sizeof(elemProp), "%s_overlay_ury", name);
            if (configGetInt(themeConfig, elemProp, &intValue))
                texture->upperRight_y = intValue;
            snprintf(elemProp, sizeof(elemProp), "%s_overlay_llx", name);
            if (configGetInt(themeConfig, elemProp, &intValue))
                texture->lowerLeft_x = intValue;
            snprintf(elemProp, sizeof(elemProp), "%s_overlay_lly", name);
            if (configGetInt(themeConfig, elemProp, &intValue))
                texture->lowerLeft_y = intValue;
            snprintf(elemProp, sizeof(elemProp), "%s_overlay_lrx", name);
            if (configGetInt(themeConfig, elemProp, &intValue))
                texture->lowerRight_x = intValue;
            snprintf(elemProp, sizeof(elemProp), "%s_overlay_lry", name);
            if (configGetInt(themeConfig, elemProp, &intValue))
                texture->lowerRight_y = intValue;
        }
    } else {
        freeImageTexture(texture);
        texture = NULL;
    }

    return texture;
}

static image_texture_t *initImageInternalTexture(config_set_t *themeConfig, const char *name)
{
    image_texture_t *texture = (image_texture_t *)malloc(sizeof(image_texture_t));
    texture->name = NULL;
    int result;

    if ((result = texLookupInternalTexId(name)) >= 0) {
        result = texLoadInternal(&texture->source, result);
        int length = strlen(name) + 1;
        texture->name = (char *)malloc(length * sizeof(char));
        memcpy(texture->name, name, length);
    }

    if (result < 0) {
        freeImageTexture(texture);
        texture = NULL;
    }

    return texture;
}

static void endMutableImage(struct theme_element *elem)
{
    mutable_image_t *mutableImage = (mutable_image_t *)elem->extended;
    if (mutableImage) {
        if (mutableImage->cache && !mutableImage->cacheLinked)
            cacheDestroyCache(mutableImage->cache);

        if (mutableImage->defaultTexture && !mutableImage->defaultTextureLinked)
            freeImageTexture(mutableImage->defaultTexture);

        if (mutableImage->overlayTexture && !mutableImage->overlayTextureLinked)
            freeImageTexture(mutableImage->overlayTexture);

        free(mutableImage);
    }

    free(elem);
}

static mutable_image_t *initMutableImage(const char *themePath, config_set_t *themeConfig, theme_t *theme, const char *name, int type, const char *cachePattern, int cacheCount, const char *defaultTexture, const char *overlayTexture)
{
    mutable_image_t *mutableImage = (mutable_image_t *)malloc(sizeof(mutable_image_t));
    mutableImage->currentUid = -1;
    mutableImage->currentConfigId = 0;
    mutableImage->currentValue = NULL;
    mutableImage->cache = NULL;
    mutableImage->cacheLinked = 0;
    mutableImage->defaultTexture = NULL;
    mutableImage->defaultTextureLinked = 0;
    mutableImage->overlayTexture = NULL;
    mutableImage->overlayTextureLinked = 0;

    char elemProp[64];

    if (type == ELEM_TYPE_ATTRIBUTE_IMAGE) {
        snprintf(elemProp, sizeof(elemProp), "%s_attribute", name);
        configGetStr(themeConfig, elemProp, &cachePattern);
        LOG("THEMES MutableImage %s: type: %s using cache pattern: %s\n", name, elementsType[type], cachePattern);
    } else if ((type == ELEM_TYPE_GAME_IMAGE) || (type == ELEM_TYPE_BACKGROUND)) {
        snprintf(elemProp, sizeof(elemProp), "%s_pattern", name);
        configGetStr(themeConfig, elemProp, &cachePattern);
        snprintf(elemProp, sizeof(elemProp), "%s_count", name);
        configGetInt(themeConfig, elemProp, &cacheCount);
        LOG("THEMES MutableImage %s: type: %s using cache pattern: %s count: %d\n", name, elementsType[type], cachePattern, cacheCount);
    }

    snprintf(elemProp, sizeof(elemProp), "%s_default", name);
    configGetStr(themeConfig, elemProp, &defaultTexture);

    if (type != ELEM_TYPE_BACKGROUND) {
        snprintf(elemProp, sizeof(elemProp), "%s_overlay", name);
        configGetStr(themeConfig, elemProp, &overlayTexture);
    }

    findDuplicate(theme->mainElems.first, cachePattern, defaultTexture, overlayTexture, mutableImage);
    findDuplicate(theme->infoElems.first, cachePattern, defaultTexture, overlayTexture, mutableImage);
    findDuplicate(theme->appsMainElems.first, cachePattern, defaultTexture, overlayTexture, mutableImage);
    findDuplicate(theme->appsInfoElems.first, cachePattern, defaultTexture, overlayTexture, mutableImage);

    if (cachePattern && !mutableImage->cache) {
        if (type == ELEM_TYPE_ATTRIBUTE_IMAGE)
            mutableImage->cache = cacheInitCache(-1, themePath, 0, cachePattern, 1);
        else
            mutableImage->cache = cacheInitCache(theme->gameCacheCount++, "ART", 1, cachePattern, cacheCount);
    }

    if (!themePath)
        if (defaultTexture && !mutableImage->defaultTexture)
            mutableImage->defaultTexture = initImageInternalTexture(themeConfig, defaultTexture);

    if (defaultTexture && !mutableImage->defaultTexture)
        mutableImage->defaultTexture = initImageTexture(themePath, themeConfig, name, defaultTexture, 0);

    if (overlayTexture && !mutableImage->overlayTexture)
        mutableImage->overlayTexture = initImageTexture(themePath, themeConfig, name, overlayTexture, 1);

    return mutableImage;
}

// StaticImage //////////////////////////////////////////////////////////////////////////////////////////////////////////////

static void drawStaticImage(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    if (gPS5Mode) {
        if (elem->type == ELEM_TYPE_BACKGROUND) {
            guiDrawBGPlasma();
        }
        return;
    }

    mutable_image_t *staticImage = (mutable_image_t *)elem->extended;
    if (staticImage->overlayTexture) {
        rmDrawOverlayPixmap(&staticImage->overlayTexture->source, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, elem->scaled, gDefaultCol,
                            &staticImage->defaultTexture->source, staticImage->overlayTexture->upperLeft_x, staticImage->overlayTexture->upperLeft_y, staticImage->overlayTexture->upperRight_x, staticImage->overlayTexture->upperRight_y,
                            staticImage->overlayTexture->lowerLeft_x, staticImage->overlayTexture->lowerLeft_y, staticImage->overlayTexture->lowerRight_x, staticImage->overlayTexture->lowerRight_y);
    } else
        rmDrawPixmap(&staticImage->defaultTexture->source, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, elem->scaled, gDefaultCol);
}

static void initStaticImage(const char *themePath, config_set_t *themeConfig, theme_t *theme, theme_element_t *elem, const char *name, const char *imageName)
{
    mutable_image_t *mutableImage = initMutableImage(themePath, themeConfig, theme, name, elem->type, NULL, 0, imageName, NULL);
    elem->extended = mutableImage;
    elem->endElem = &endMutableImage;

    if (mutableImage->defaultTexture)
        elem->drawElem = &drawStaticImage;
    else
        LOG("THEMES StaticImage %s: NO image name, elem disabled !!\n", name);
}

// GameImage ////////////////////////////////////////////////////////////////////////////////////////////////////////////////

static item_list_t *resolveThemeGameItem(void *fallbackSupport, int itemId, int *sourceId)
{
    item_list_t *support = (item_list_t *)fallbackSupport;
    if (!oplResolveGameItem(itemId, support, &support, sourceId))
        return NULL;
    return support;
}

static int themeGameItemIsAvailable(void *fallbackSupport, int itemId)
{
    int sourceId;
    item_list_t *support = resolveThemeGameItem(fallbackSupport, itemId, &sourceId);
    opl_io_module_t *owner;
    int encodedItem = oplIsGameItemIdEncoded(itemId);

    if (support == NULL || !support->enabled || sourceId < 0)
        return 0;

    owner = (opl_io_module_t *)support->owner;
    if (owner == NULL)
        return 0;

    if (!encodedItem && owner->menuItem.visible == 0)
        return 0;

    if (support->itemGetCount && sourceId >= support->itemGetCount(support))
        return 0;

    return 1;
}

static GSTEXTURE *getGameImageTexture(image_cache_t *cache, void *support, struct submenu_item *item)
{
    if (gEnableArt) {
        int sourceId;
        item_list_t *list = resolveThemeGameItem(support, item->id, &sourceId);
        if (list != NULL) {
            char *startup = list->itemGetStartup(list, sourceId);
            return cacheGetTexture(cache, list, &item->cache_id[cache->userId], &item->cache_uid[cache->userId], startup);
        }
    }

    return NULL;
}

static void drawGameImage(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    if (gPS5Mode) {
        if (elem->type == ELEM_TYPE_BACKGROUND) {
            guiDrawBGPlasma();
        }
        return;
    }

    mutable_image_t *gameImage = (mutable_image_t *)elem->extended;
    if (item) {
        GSTEXTURE *texture = getGameImageTexture(gameImage->cache, menu->item->userdata, &item->item);
        if (!texture || !texture->Mem) {
            if (gameImage->defaultTexture)
                texture = &gameImage->defaultTexture->source;
            else {
                if (elem->type == ELEM_TYPE_BACKGROUND)
                    guiDrawBGPlasma();
                return;
            }
        }

        if (gameImage->overlayTexture) {
            rmDrawOverlayPixmap(&gameImage->overlayTexture->source, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, elem->scaled, gDefaultCol,
                                texture, gameImage->overlayTexture->upperLeft_x, gameImage->overlayTexture->upperLeft_y, gameImage->overlayTexture->upperRight_x, gameImage->overlayTexture->upperRight_y,
                                gameImage->overlayTexture->lowerLeft_x, gameImage->overlayTexture->lowerLeft_y, gameImage->overlayTexture->lowerRight_x, gameImage->overlayTexture->lowerRight_y);
        } else
            rmDrawPixmap(texture, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, elem->scaled, gDefaultCol);

    } else if (elem->type == ELEM_TYPE_BACKGROUND) {
        if (gameImage->defaultTexture)
            rmDrawPixmap(&gameImage->defaultTexture->source, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, elem->scaled, gDefaultCol);
        else
            guiDrawBGPlasma();
    }
}

static void initGameImage(const char *themePath, config_set_t *themeConfig, theme_t *theme, theme_element_t *elem, const char *name, const char *pattern, int count, const char *texture, const char *overlay)
{
    mutable_image_t *mutableImage = initMutableImage(themePath, themeConfig, theme, name, elem->type, pattern, count, texture, overlay);
    elem->extended = mutableImage;
    elem->endElem = &endMutableImage;

    if (mutableImage->cache)
        elem->drawElem = &drawGameImage;
    else
        LOG("THEMES GameImage %s: NO pattern, elem disabled !!\n", name);
}

// AttributeImage ///////////////////////////////////////////////////////////////////////////////////////////////////////////

static void drawAttributeImage(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    mutable_image_t *attributeImage = (mutable_image_t *)elem->extended;
    if (config) {
        if (attributeImage->currentConfigId != config->uid) {
            // force refresh
            attributeImage->currentUid = -1;
            attributeImage->currentConfigId = config->uid;
            attributeImage->currentValue = NULL;
            configGetStr(config, attributeImage->cache->suffix, (const char **)&attributeImage->currentValue);
        }
        if (attributeImage->currentValue) {
            if (thmGetGuiValue() == 0) {
                int texId;
                char *seppos = strchr(attributeImage->currentValue, '/');
                if (!seppos)
                    texId = texLookupInternalTexId(attributeImage->currentValue);
                else {
                    char imgName[32];
                    snprintf(imgName, sizeof(imgName), "%s_%s", attributeImage->cache->suffix, &seppos[1]);
                    texId = texLookupInternalTexId(&imgName[0]);
                }
                GSTEXTURE *texture = thmGetTexture(texId);
                if (texture && texture->Mem)
                    rmDrawPixmap(texture, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, elem->scaled, gDefaultCol);

                return;
            } else {
                int posZ = 0;
                GSTEXTURE *texture = cacheGetTexture(attributeImage->cache, menu->item->userdata, &posZ, &attributeImage->currentUid, attributeImage->currentValue);
                if (texture && texture->Mem) {
                    if (attributeImage->overlayTexture) {
                        rmDrawOverlayPixmap(&attributeImage->overlayTexture->source, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, elem->scaled, gDefaultCol,
                                            texture, attributeImage->overlayTexture->upperLeft_x, attributeImage->overlayTexture->upperLeft_y, attributeImage->overlayTexture->upperRight_x, attributeImage->overlayTexture->upperRight_y,
                                            attributeImage->overlayTexture->lowerLeft_x, attributeImage->overlayTexture->lowerLeft_y, attributeImage->overlayTexture->lowerRight_x, attributeImage->overlayTexture->lowerRight_y);
                    } else
                        rmDrawPixmap(texture, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, elem->scaled, gDefaultCol);

                    return;
                }
            }
        }
    }
    if (attributeImage->defaultTexture)
        rmDrawPixmap(&attributeImage->defaultTexture->source, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, elem->scaled, gDefaultCol);
}

static void initAttributeImage(const char *themePath, config_set_t *themeConfig, theme_t *theme, theme_element_t *elem, const char *name)
{
    mutable_image_t *mutableImage = initMutableImage(themePath, themeConfig, theme, name, elem->type, NULL, 1, NULL, NULL);
    elem->extended = mutableImage;
    elem->endElem = &endMutableImage;

    if (mutableImage->cache)
        elem->drawElem = &drawAttributeImage;
    else
        LOG("THEMES AttributeImage %s: NO attribute, elem disabled !!\n", name);
}

// BasicElement /////////////////////////////////////////////////////////////////////////////////////////////////////////////

static void endBasic(theme_element_t *elem)
{
    if (elem->extended)
        free(elem->extended);

    free(elem);
}

static theme_element_t *initBasic(const char *themePath, config_set_t *themeConfig, theme_t *theme, const char *name, int type, int x, int y, short aligned, int w, int h, short scaled, u64 color, int font)
{
    int intValue;
    unsigned char charColor[3];
    const char *temp;
    char elemProp[64];

    theme_element_t *elem = (theme_element_t *)malloc(sizeof(theme_element_t));

    elem->type = type;
    elem->extended = NULL;
    elem->drawElem = NULL;
    elem->endElem = &endBasic;
    elem->next = NULL;

    snprintf(elemProp, sizeof(elemProp), "%s_x", name);
    if (configGetStr(themeConfig, elemProp, &temp)) {
        if (!strncmp(temp, "POS_MID", 7))
            x = screenWidth >> 1;
        else
            x = atoi(temp);
    }
    if (x < 0)
        elem->posX = screenWidth + x;
    else
        elem->posX = x;

    snprintf(elemProp, sizeof(elemProp), "%s_y", name);
    if (configGetStr(themeConfig, elemProp, &temp)) {
        if (!strncmp(temp, "POS_MID", 7))
            y = screenHeight >> 1;
        else
            y = atoi(temp);
    }
    if (y < 0)
        elem->posY = ceil((screenHeight + y) * theme->usedHeight / screenHeight);
    else
        elem->posY = y;

    snprintf(elemProp, sizeof(elemProp), "%s_width", name);
    if (configGetStr(themeConfig, elemProp, &temp)) {
        if (!strncmp(temp, "DIM_INF", 7))
            elem->width = screenWidth;
        else
            elem->width = atoi(temp);
    } else
        elem->width = w;

    snprintf(elemProp, sizeof(elemProp), "%s_height", name);
    if (configGetStr(themeConfig, elemProp, &temp)) {
        if (!strncmp(temp, "DIM_INF", 7))
            elem->height = screenHeight;
        else
            elem->height = atoi(temp);
    } else
        elem->height = h;

    snprintf(elemProp, sizeof(elemProp), "%s_aligned", name);
    if (configGetInt(themeConfig, elemProp, &intValue))
        elem->aligned = (intValue == 0) ? ALIGN_NONE : ALIGN_CENTER;
    else
        elem->aligned = aligned;

    snprintf(elemProp, sizeof(elemProp), "%s_scaled", name);
    if (configGetInt(themeConfig, elemProp, &intValue))
        elem->scaled = (intValue == 0) ? SCALING_NONE : SCALING_RATIO;
    else
        elem->scaled = scaled;

    snprintf(elemProp, sizeof(elemProp), "%s_color", name);
    if (configGetColor(themeConfig, elemProp, charColor))
        elem->color = GS_SETREG_RGBA(charColor[0], charColor[1], charColor[2], 0x80);
    else
        elem->color = color;

    elem->font = font;
    snprintf(elemProp, sizeof(elemProp), "%s_font", name);
    if (configGetInt(themeConfig, elemProp, &intValue)) {
        if (intValue > 0 && intValue < THM_MAX_FONTS)
            elem->font = theme->fonts[intValue];
    }

    return elem;
}

// Internal elements ////////////////////////////////////////////////////////////////////////////////////////////////////////
static void drawBackground(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    guiDrawBGPlasma();
}

static void initBackground(const char *themePath, config_set_t *themeConfig, theme_t *theme, theme_element_t *elem, const char *name, const char *pattern, int count, const char *texture)
{
    mutable_image_t *mutableImage = initMutableImage(themePath, themeConfig, theme, name, elem->type, pattern, count, texture, NULL);
    elem->extended = mutableImage;
    elem->endElem = &endMutableImage;

    if (mutableImage->cache)
        elem->drawElem = &drawGameImage;
    else if (mutableImage->defaultTexture)
        elem->drawElem = &drawStaticImage;
    else
        elem->drawElem = &drawBackground;
}

static void drawMenuIcon(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    if (gPS5Mode)
        return;

    GSTEXTURE *menuIconTex = thmGetTexture(menu->item->icon_id);
    if (menuIconTex && menuIconTex->Mem)
        rmDrawPixmap(menuIconTex, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, elem->scaled, gDefaultCol);
}

static int findMenuNext(struct menu_list *menu)
{
    struct menu_list *next = menu->next;
    while (next != NULL && next->item->visible == 0)
        next = next->next;

    return next == NULL ? 0 : next->item->visible;
}

static int findMenuPrev(struct menu_list *menu)
{
    struct menu_list *prev = menu->prev;
    while (prev != NULL && prev->item->visible == 0)
        prev = prev->prev;

    return prev == NULL ? 0 : prev->item->visible;
}

static void drawMenuText(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    if (gPS5Mode)
        return;

    GSTEXTURE *leftIconTex = NULL, *rightIconTex = NULL;
    if (findMenuPrev(menu) != 0)
        leftIconTex = thmGetTexture(LEFT_ICON);
    if (findMenuNext(menu) != 0)
        rightIconTex = thmGetTexture(RIGHT_ICON);

    if (elem->aligned) {
        int offset = elem->width >> 1;
        if (leftIconTex && leftIconTex->Mem)
            rmDrawPixmap(leftIconTex, elem->posX - offset, elem->posY, elem->aligned, 20, 20, elem->scaled, gDefaultCol);
        if (rightIconTex && rightIconTex->Mem)
            rmDrawPixmap(rightIconTex, elem->posX + offset, elem->posY, elem->aligned, 20, 20, elem->scaled, gDefaultCol);
    } else {
        if (leftIconTex && leftIconTex->Mem)
            rmDrawPixmap(leftIconTex, elem->posX - leftIconTex->Width, elem->posY, elem->aligned, 20, 20, elem->scaled, gDefaultCol);
        if (rightIconTex && rightIconTex->Mem)
            rmDrawPixmap(rightIconTex, elem->posX + elem->width, elem->posY, elem->aligned, 20, 20, elem->scaled, gDefaultCol);
    }
    fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, 0, 0, menuItemGetText(menu->item), elem->color);
}

static void drawBDMIndex(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    item_list_t *itemList = menu->item->userdata;
    // Only render for bdm modes and if current mode is visible
    if (itemList->mode >= ETH_MODE || menu->item->visible == 0)
        return;

    // Only render if multiple mass devices are connected
    if (itemList->mode == 0 && menu->next->item->visible == 0)
        return;

    char imgName[32];
    snprintf(imgName, sizeof(imgName), "Index_%d", itemList->mode);

    GSTEXTURE *indexTex = thmGetTexture(texLookupInternalTexId(&imgName[0]));
    if (indexTex && indexTex->Mem)
        rmDrawPixmap(indexTex, elem->posX, elem->posY, elem->aligned, elem->width, elem->height, elem->scaled, gDefaultCol);
}

static int gPS5RegFont = -1;
static int gPS5SemiBoldFont = -1;
static int gPS5BoldFont = -1;
static int gPS5HeaderFont = -1;
static int gPS5TitleFont = -1;
static int gPS5SmallFont = -1;
static float gPS5AnimPos = -1.0f;

int gPS5ActiveTab = 0; // 0 = Games, 1 = Settings, 2 = Apps
static int gPS5UserHasNavigated = 0;
GSTEXTURE gPS5InstagramTex;
int gPS5InstagramTexLoaded = 0;

static GSTEXTURE gPS5MaskTex;
static GSTEXTURE gPS5InvMaskTex;
static GSTEXTURE gAeroBorderTex;
static GSTEXTURE gAeroBgTex;
static GSTEXTURE gAeroGlossTex;
static GSTEXTURE gAeroBubbleTex;
static GSTEXTURE gAeroWaveTex;
static GSTEXTURE gAeroGlowTex;
static GSTEXTURE gAeroDiscTex;
static GSTEXTURE gAeroSparkleTex;
static int gPS5MasksInitialized = 0;

extern void *roboto_regular_raw;
extern int size_roboto_regular_raw;
extern void *roboto_bold_raw;
extern int size_roboto_bold_raw;
extern void *roboto_semi_bold_raw;
extern int size_roboto_semi_bold_raw;

static u8 aeroClampByte(float v)
{
    if (v < 0.0f) return 0;
    if (v > 255.0f) return 255;
    return (u8)(v + 0.5f);
}

static u8 aeroClampAlpha(float v)
{
    if (v < 0.0f) return 0;
    if (v > 128.0f) return 128;
    return (u8)(v + 0.5f);
}

typedef struct {
    const char *name;
    // 5 vertical sky gradient stops (0..255)
    float s0[3], s1[3], s2[3], s3[3], s4[3];
    // Horizon arc glow delta
    float hillDelta[3];
    // Active pill glow, fill, rim
    u8 pillGlow[3];
    u8 pillFill[3];
    u8 pillRim[3];
    // Wave ribbons
    u8 wave1[3];
    u8 wave2[3];
    // Screensaver CRT-safe deep nocturnal backdrop & bubble tint
    u8 ssDark[3];
    u8 ssGlow[3];
    u8 ssBubble[3];
} aero_palette_t;

static const aero_palette_t gAeroPalettes[4] = {
    // 0: Aqua Sky (Classic Frutiger Aero cerulean & spring mint)
    {
        "Aqua Sky",
        { 98.0f, 204.0f, 255.0f },
        { 32.0f, 168.0f, 244.0f },
        { 18.0f, 146.0f, 226.0f },
        { 56.0f, 214.0f, 186.0f },
        { 16.0f, 122.0f, 196.0f },
        { 26.0f, 44.0f, -10.0f },
        { 0x52, 0xE8, 0xFF }, { 0x0C, 0x98, 0xEE }, { 0xEE, 0xFC, 0xFF },
        { 0xE0, 0xFB, 0xFF }, { 0x98, 0xFF, 0xDC },
        { 0x04, 0x16, 0x2A }, { 0x1E, 0x9C, 0xE6 }, { 0x76, 0x80, 0x80 }
    },
    // 1: Sakura Pink (Fruity Girl Aero / Y2K rose-blossom & pearl lilac)
    {
        "Sakura Pink",
        { 255.0f, 192.0f, 228.0f },
        { 242.0f, 134.0f, 196.0f },
        { 212.0f, 114.0f, 214.0f },
        { 252.0f, 178.0f, 216.0f },
        { 168.0f,  92.0f, 176.0f },
        { 38.0f,  26.0f,  32.0f },
        { 0xFF, 0xA8, 0xE8 }, { 0xE2, 0x48, 0x9E }, { 0xFF, 0xEC, 0xF8 },
        { 0xFF, 0xE4, 0xF6 }, { 0xE4, 0xC4, 0xFF },
        { 0x1E, 0x07, 0x1A }, { 0xE8, 0x58, 0xB8 }, { 0x80, 0x6A, 0x7C }
    },
    // 2: Mint Glass (2000s Eco-Crystal Wii/PS2 fresh emerald & ice aqua)
    {
        "Mint Glass",
        { 168.0f, 250.0f, 226.0f },
        {  56.0f, 212.0f, 178.0f },
        {  22.0f, 176.0f, 152.0f },
        { 118.0f, 236.0f, 168.0f },
        {  18.0f, 132.0f, 126.0f },
        {  30.0f,  42.0f,  12.0f },
        { 0x76, 0xFF, 0xCC }, { 0x12, 0xB4, 0x8A }, { 0xE8, 0xFF, 0xF4 },
        { 0xDC, 0xFF, 0xEE }, { 0xB4, 0xF8, 0xFF },
        { 0x05, 0x1D, 0x18 }, { 0x24, 0xC8, 0x9C }, { 0x6E, 0x80, 0x78 }
    },
    // 3: Sunset Peach (Warm Y2K apricot-coral & golden pearlescent horizon)
    {
        "Sunset Peach",
        { 255.0f, 214.0f, 170.0f },
        { 250.0f, 152.0f, 118.0f },
        { 232.0f, 118.0f, 126.0f },
        { 255.0f, 194.0f, 132.0f },
        { 176.0f,  86.0f, 108.0f },
        {  40.0f,  28.0f,  10.0f },
        { 0xFF, 0xC6, 0x88 }, { 0xE6, 0x68, 0x52 }, { 0xFF, 0xF2, 0xE4 },
        { 0xFF, 0xEC, 0xD2 }, { 0xFF, 0xB8, 0xCC },
        { 0x1F, 0x0C, 0x0A }, { 0xE8, 0x7E, 0x52 }, { 0x80, 0x72, 0x66 }
    }
};

static int gAeroLoadedPalette = -1;

static const aero_palette_t *aeroGetPalette(void)
{
    int idx = gPS5AeroPalette;
    if (idx < 0 || idx > 3)
        idx = 0;
    return &gAeroPalettes[idx];
}

const char *thmGetAeroPaletteName(int idx)
{
    if (idx < 0 || idx > 3)
        idx = 0;
    return gAeroPalettes[idx].name;
}

static void aeroFillBgTexturePixels(void)
{
    struct pixel_32 { u8 r, g, b, a; };
    const aero_palette_t *pal = aeroGetPalette();
    int w = gAeroBgTex.Width;
    int h = gAeroBgTex.Height;
    int x, y;

    if (!gAeroBgTex.Mem || w <= 0 || h <= 0)
        return;

    struct pixel_32 *p = (struct pixel_32 *)gAeroBgTex.Mem;
    for (y = 0; y < h; y++) {
        float v = (float)y / (float)(h - 1);
        for (x = 0; x < w; x++) {
            float u = (float)x / (float)(w - 1);
            float r, g, b;

            if (v < 0.28f) {
                float t = v / 0.28f;
                r = pal->s0[0] + (pal->s1[0] - pal->s0[0]) * t;
                g = pal->s0[1] + (pal->s1[1] - pal->s0[1]) * t;
                b = pal->s0[2] + (pal->s1[2] - pal->s0[2]) * t;
            } else if (v < 0.58f) {
                float t = (v - 0.28f) / 0.30f;
                r = pal->s1[0] + (pal->s2[0] - pal->s1[0]) * t;
                g = pal->s1[1] + (pal->s2[1] - pal->s1[1]) * t;
                b = pal->s1[2] + (pal->s2[2] - pal->s1[2]) * t;
            } else if (v < 0.82f) {
                float t = (v - 0.58f) / 0.24f;
                r = pal->s2[0] + (pal->s3[0] - pal->s2[0]) * t;
                g = pal->s2[1] + (pal->s3[1] - pal->s2[1]) * t;
                b = pal->s2[2] + (pal->s3[2] - pal->s2[2]) * t;
            } else {
                float t = (v - 0.82f) / 0.18f;
                r = pal->s3[0] + (pal->s4[0] - pal->s3[0]) * t;
                g = pal->s3[1] + (pal->s4[1] - pal->s3[1]) * t;
                b = pal->s3[2] + (pal->s4[2] - pal->s3[2]) * t;
            }

            // Upper-right sunlit bloom
            {
                float dx = (u - 0.78f) * 1.33f;
                float dy = (v - 0.14f);
                float d2 = dx * dx + dy * dy;
                float sun = 1.0f / (1.0f + d2 * 6.5f);
                r += sun * 78.0f;
                g += sun * 72.0f;
                b += sun * 50.0f;
            }

            // Upper-left airy cloud mist
            {
                float dx = (u - 0.18f) * 1.2f;
                float dy = (v - 0.22f) * 1.6f;
                float cloud = 1.0f / (1.0f + (dx * dx + dy * dy) * 7.0f);
                r += cloud * 38.0f;
                g += cloud * 36.0f;
                b += cloud * 30.0f;
            }

            // Soft diagonal aurora/sunbeam rays
            {
                float ray1 = sinf((u * 5.2f + v * 2.4f) * 1.4f);
                if (ray1 > 0.0f) {
                    float beam = ray1 * ray1 * (1.0f - v * 0.65f) * 20.0f;
                    r += beam * 0.92f;
                    g += beam * 0.96f;
                    b += beam * 0.96f;
                }
            }

            // Curved Frutiger Aero horizon arc glow
            {
                float hillY = 0.76f + 0.06f * sinf(u * 4.2f - 0.7f);
                float distH = fabsf(v - hillY);
                if (distH < 0.20f) {
                    float glow = 1.0f - (distH / 0.20f);
                    glow = glow * glow;
                    r += glow * pal->hillDelta[0];
                    g += glow * pal->hillDelta[1];
                    b += glow * pal->hillDelta[2];
                }
            }

            int idx = y * w + x;
            p[idx].r = aeroClampByte(r);
            p[idx].g = aeroClampByte(g);
            p[idx].b = aeroClampByte(b);
            p[idx].a = 0x80;
        }
    }
    gAeroLoadedPalette = gPS5AeroPalette;
}

void thmRebuildAeroWallpaper(void)
{
    if (!gAeroBgTex.Mem)
        return;
    rmUnloadTexture(&gAeroBgTex);
    aeroFillBgTexturePixels();
}

static void initAeroProceduralTextures(void)
{
    struct pixel_32 { u8 r, g, b, a; };
    int x, y;

    // 1. Frutiger Aero Sky-Aqua-Spring Horizon Background (128x96, bilinear filtered)
    {
        int w = 128, h = 96;
        int sz = gsKit_texture_size_ee(w, h, GS_PSM_CT32);
        gAeroBgTex.Width = w;
        gAeroBgTex.Height = h;
        gAeroBgTex.PSM = GS_PSM_CT32;
        gAeroBgTex.Filter = GS_FILTER_LINEAR;
        gAeroBgTex.Delayed = 1;
        gAeroBgTex.Mem = memalign(128, sz);

        aeroFillBgTexturePixels();
    }

    // 2. Curved Glossy Gel Highlight Overlay (128x64, neutral 0x80 RGB for exact tinting)
    {
        int w = 128, h = 64;
        int sz = gsKit_texture_size_ee(w, h, GS_PSM_CT32);
        gAeroGlossTex.Width = w;
        gAeroGlossTex.Height = h;
        gAeroGlossTex.PSM = GS_PSM_CT32;
        gAeroGlossTex.Filter = GS_FILTER_LINEAR;
        gAeroGlossTex.Delayed = 1;
        gAeroGlossTex.Mem = memalign(128, sz);

        if (gAeroGlossTex.Mem) {
            struct pixel_32 *p = (struct pixel_32 *)gAeroGlossTex.Mem;
            for (y = 0; y < h; y++) {
                float v = (float)y / (float)(h - 1);
                for (x = 0; x < w; x++) {
                    float u = (float)x / (float)(w - 1);
                    float curve = 0.52f - 0.08f * sinf(u * 3.1415926f);
                    float a = 0.0f;

                    // Soft edge fade near left/right corners so gloss sits cleanly inside rounded panels
                    float edgeFade = 1.0f;
                    if (u < 0.06f) edgeFade = u / 0.06f;
                    else if (u > 0.94f) edgeFade = (1.0f - u) / 0.06f;

                    if (v < curve) {
                        float t = v / curve;
                        a = (1.0f - t * 0.72f) * 108.0f;
                        if (v < 0.06f) {
                            a += (1.0f - v / 0.06f) * 20.0f;
                        }
                    } else if (v < curve + 0.07f) {
                        float t = (v - curve) / 0.07f;
                        a = (1.0f - t) * 24.0f;
                    } else if (v > 0.84f) {
                        // Subtle bottom glass bounce reflection
                        float t = (v - 0.84f) / 0.16f;
                        a = t * t * 22.0f;
                    }

                    int idx = y * w + x;
                    p[idx].r = 0x80;
                    p[idx].g = 0x80;
                    p[idx].b = 0x80;
                    p[idx].a = aeroClampAlpha(a * edgeFade);
                }
            }
        }
    }

    // 3. Shimmering Glossy Crystal Water Bubble (64x64)
    {
        int w = 64, h = 64;
        int sz = gsKit_texture_size_ee(w, h, GS_PSM_CT32);
        gAeroBubbleTex.Width = w;
        gAeroBubbleTex.Height = h;
        gAeroBubbleTex.PSM = GS_PSM_CT32;
        gAeroBubbleTex.Filter = GS_FILTER_LINEAR;
        gAeroBubbleTex.Delayed = 1;
        gAeroBubbleTex.Mem = memalign(128, sz);

        if (gAeroBubbleTex.Mem) {
            struct pixel_32 *p = (struct pixel_32 *)gAeroBubbleTex.Mem;
            for (y = 0; y < h; y++) {
                float ny = ((float)y - 31.5f) / 29.5f;
                for (x = 0; x < w; x++) {
                    float nx = ((float)x - 31.5f) / 29.5f;
                    float d = sqrtf(nx * nx + ny * ny);
                    int idx = y * w + x;

                    if (d >= 1.0f) {
                        p[idx].r = 255;
                        p[idx].g = 255;
                        p[idx].b = 255;
                        p[idx].a = 0;
                        continue;
                    }

                    float aa = (d > 0.92f) ? (1.0f - (d - 0.92f) / 0.08f) : 1.0f;
                    float rim = d * d * d;
                    float bodyA = 14.0f + rim * 76.0f;

                    float r = 200.0f + rim * 55.0f;
                    float g = 244.0f + rim * 11.0f;
                    float b = 255.0f;

                    // Curved glossy upper-left specular reflection
                    {
                        float sx = (nx + 0.34f) * 1.45f;
                        float sy = (ny + 0.36f) * 1.85f;
                        float sd2 = sx * sx + sy * sy;
                        float spec = 1.0f - sd2 * 2.4f;
                        if (spec > 0.0f) {
                            spec = spec * spec;
                            bodyA += spec * 88.0f;
                            r = r + (255.0f - r) * spec;
                            g = g + (255.0f - g) * spec;
                            b = 255.0f;
                        }
                    }

                    // Pinpoint sparkle dot
                    {
                        float sx = nx + 0.14f;
                        float sy = ny + 0.56f;
                        float sd2 = sx * sx + sy * sy;
                        if (sd2 < 0.025f) {
                            float sp = 1.0f - sd2 / 0.025f;
                            bodyA += sp * 60.0f;
                            r = 255.0f;
                            g = 255.0f;
                            b = 255.0f;
                        }
                    }

                    // Iridescent mint-aqua lower-right caustic bounce
                    {
                        float cx = (nx - 0.32f) * 1.35f;
                        float cy = (ny - 0.36f) * 1.55f;
                        float cd2 = cx * cx + cy * cy;
                        float caust = 1.0f - cd2 * 2.2f;
                        if (caust > 0.0f) {
                            bodyA += caust * 38.0f;
                            r -= caust * 45.0f;
                            g += caust * 16.0f;
                            b -= caust * 20.0f;
                        }
                    }

                    p[idx].r = aeroClampByte(r);
                    p[idx].g = aeroClampByte(g);
                    p[idx].b = aeroClampByte(b);
                    p[idx].a = aeroClampAlpha(bodyA * aa);
                }
            }
        }
    }

    // 4. PlayStation XMB / Aero Silk Wave Ribbon Texture (128x32, neutral 0x80 RGB)
    {
        int w = 128, h = 32;
        int sz = gsKit_texture_size_ee(w, h, GS_PSM_CT32);
        gAeroWaveTex.Width = w;
        gAeroWaveTex.Height = h;
        gAeroWaveTex.PSM = GS_PSM_CT32;
        gAeroWaveTex.Filter = GS_FILTER_LINEAR;
        gAeroWaveTex.Delayed = 1;
        gAeroWaveTex.Mem = memalign(128, sz);

        if (gAeroWaveTex.Mem) {
            struct pixel_32 *p = (struct pixel_32 *)gAeroWaveTex.Mem;
            for (y = 0; y < h; y++) {
                float v = (float)y / (float)(h - 1);
                float sv = sinf(v * 3.1415926f);
                float core = sv * sv * sv;
                float edge = (v > 0.36f && v < 0.56f) ? sinf(((v - 0.36f) / 0.20f) * 3.1415926f) : 0.0f;
                for (x = 0; x < w; x++) {
                    float u = (float)x / (float)(w - 1);
                    float su = sinf(u * 3.1415926f);
                    float hFade = sqrtf(su < 0.0f ? 0.0f : su);
                    float a = (core * 72.0f + edge * 54.0f) * hFade;
                    int idx = y * w + x;
                    p[idx].r = 0x80;
                    p[idx].g = 0x80;
                    p[idx].b = 0x80;
                    p[idx].a = aeroClampAlpha(a);
                }
            }
        }
    }

    // 5. Soft Radial Glow Halo Texture (64x64, neutral 0x80 RGB)
    {
        int w = 64, h = 64;
        int sz = gsKit_texture_size_ee(w, h, GS_PSM_CT32);
        gAeroGlowTex.Width = w;
        gAeroGlowTex.Height = h;
        gAeroGlowTex.PSM = GS_PSM_CT32;
        gAeroGlowTex.Filter = GS_FILTER_LINEAR;
        gAeroGlowTex.Delayed = 1;
        gAeroGlowTex.Mem = memalign(128, sz);

        if (gAeroGlowTex.Mem) {
            struct pixel_32 *p = (struct pixel_32 *)gAeroGlowTex.Mem;
            for (y = 0; y < h; y++) {
                float ny = ((float)y - 31.5f) / 31.5f;
                for (x = 0; x < w; x++) {
                    float nx = ((float)x - 31.5f) / 31.5f;
                    float d2 = nx * nx + ny * ny;
                    float g = (d2 < 1.0f) ? (1.0f - d2) : 0.0f;
                    g = g * g;
                    int idx = y * w + x;
                    p[idx].r = 0x80;
                    p[idx].g = 0x80;
                    p[idx].b = 0x80;
                    p[idx].a = aeroClampAlpha(g * 128.0f);
                }
            }
        }
    }

    // 6. Retro 2000s Iridescent PS2 Mini-Disc / Optical CD-ROM Texture (64x64 power-of-2 for PS2 GS!)
    {
        int w = 64, h = 64;
        int sz = gsKit_texture_size_ee(w, h, GS_PSM_CT32);
        gAeroDiscTex.Width = w;
        gAeroDiscTex.Height = h;
        gAeroDiscTex.PSM = GS_PSM_CT32;
        gAeroDiscTex.Filter = GS_FILTER_LINEAR;
        gAeroDiscTex.Delayed = 1;
        gAeroDiscTex.Mem = memalign(128, sz);

        if (gAeroDiscTex.Mem) {
            struct pixel_32 *p = (struct pixel_32 *)gAeroDiscTex.Mem;
            for (y = 0; y < h; y++) {
                float ny = ((float)y - 31.5f) / 29.5f;
                for (x = 0; x < w; x++) {
                    float nx = ((float)x - 31.5f) / 29.5f;
                    float d = sqrtf(nx * nx + ny * ny);
                    int idx = y * w + x;

                    if (d >= 1.0f || d <= 0.20f) {
                        p[idx].r = 255;
                        p[idx].g = 255;
                        p[idx].b = 255;
                        p[idx].a = 0;
                        continue;
                    }

                    // Smooth outer & inner AA
                    float aa = 1.0f;
                    if (d > 0.92f) aa = (1.0f - d) / 0.08f;
                    else if (d < 0.26f) aa = (d - 0.20f) / 0.06f;

                    // Translucent inner polycarbonate hub ring (0.20 .. 0.37)
                    if (d < 0.37f) {
                        float ring = (d > 0.33f) ? 1.0f : 0.55f;
                        p[idx].r = aeroClampByte(205.0f + ring * 45.0f);
                        p[idx].g = aeroClampByte(236.0f + ring * 18.0f);
                        p[idx].b = 255;
                        p[idx].a = aeroClampAlpha((68.0f + ring * 38.0f) * aa);
                        continue;
                    }

                    // Iridescent rainbow optical data surface (classic PS2 aqua-silver prism!)
                    float ang = atan2f(ny, nx);
                    float prism = sinf(ang * 2.0f + d * 3.0f);
                    float gleam = sinf(ang * 2.0f - 0.8f);
                    float r = 178.0f + prism * 52.0f + (gleam > 0.55f ? (gleam - 0.55f) * 145.0f : 0.0f);
                    float g = 224.0f + sinf(ang * 2.0f + 1.9f) * 28.0f + (gleam > 0.55f ? (gleam - 0.55f) * 120.0f : 0.0f);
                    float b = 250.0f + cosf(ang * 2.0f + 0.6f) * 16.0f;

                    // Subtle concentric optical track grooves & crisp silver outer rim
                    float groove = sinf(d * 48.0f) * 8.0f;
                    r += groove;
                    g += groove;
                    if (d > 0.90f) {
                        r = 248.0f;
                        g = 252.0f;
                        b = 255.0f;
                    }

                    p[idx].r = aeroClampByte(r);
                    p[idx].g = aeroClampByte(g);
                    p[idx].b = aeroClampByte(b);
                    p[idx].a = aeroClampAlpha(118.0f * aa);
                }
            }
        }
    }

    // 7. Cute Y2K / Frutiger Aero 4-Point Twinkling Sparkle Star (32x32, neutral 0x80 RGB)
    {
        int w = 32, h = 32;
        int sz = gsKit_texture_size_ee(w, h, GS_PSM_CT32);
        gAeroSparkleTex.Width = w;
        gAeroSparkleTex.Height = h;
        gAeroSparkleTex.PSM = GS_PSM_CT32;
        gAeroSparkleTex.Filter = GS_FILTER_LINEAR;
        gAeroSparkleTex.Delayed = 1;
        gAeroSparkleTex.Mem = memalign(128, sz);

        if (gAeroSparkleTex.Mem) {
            struct pixel_32 *p = (struct pixel_32 *)gAeroSparkleTex.Mem;
            for (y = 0; y < h; y++) {
                float ny = ((float)y - 15.5f) / 14.5f;
                float ay = fabsf(ny);
                for (x = 0; x < w; x++) {
                    float nx = ((float)x - 15.5f) / 14.5f;
                    float ax = fabsf(nx);
                    float d = sqrtf(nx * nx + ny * ny);
                    float core = (d < 1.0f) ? (1.0f - d) : 0.0f;
                    float rayH = (ax < 1.0f) ? (1.0f - ax) * (1.0f / (1.0f + ay * ay * 42.0f)) : 0.0f;
                    float rayV = (ay < 1.0f) ? (1.0f - ay) * (1.0f / (1.0f + ax * ax * 42.0f)) : 0.0f;
                    float val = core * core * core * 0.9f + (rayH + rayV) * 0.85f;
                    if (val > 1.0f) val = 1.0f;
                    int idx = y * w + x;
                    p[idx].r = 0x80;
                    p[idx].g = 0x80;
                    p[idx].b = 0x80;
                    p[idx].a = aeroClampAlpha(val * 128.0f);
                }
            }
        }
    }
}

static void initPS5MaskTextures(void)
{
    if (gPS5MasksInitialized) return;

    // 1. Override slot 0 default font with embedded roboto_regular.ttf (larger 20px for 4:3 TV readability)
    if (fntLoadDefaultMem(&roboto_regular_raw, size_roboto_regular_raw) == 0) {
        LOG("THEMES Overrode default slot 0 font with embedded roboto_regular\n");
    } else {
        LOG("THEMES Failed to override slot 0 with embedded roboto_regular!\n");
    }

    // Set default system theme font slot to 0
    if (gTheme) {
        gTheme->fonts[0] = 0;
    }

    // Set gPS5RegFont to use default slot 0 (Roboto Regular 20px)
    gPS5RegFont = 0;

    // 2. Load embedded roboto fonts sized generously for crisp 4:3 CRT/LCD TV legibility
    gPS5HeaderFont = fntLoadFileMem(&roboto_bold_raw, size_roboto_bold_raw, 24);
    gPS5TitleFont = fntLoadFileMem(&roboto_bold_raw, size_roboto_bold_raw, 30);
    gPS5SmallFont = fntLoadFileMem(&roboto_semi_bold_raw, size_roboto_semi_bold_raw, 16);
    gPS5SemiBoldFont = fntLoadFileMem(&roboto_semi_bold_raw, size_roboto_semi_bold_raw, 20);
    gPS5BoldFont = gPS5HeaderFont;
    if (gPS5HeaderFont != -1 && gPS5TitleFont != -1) {
        LOG("THEMES Loaded Aero bold header (24) and title (30) fonts from embedded roboto_bold\n");
    } else {
        LOG("THEMES Failed to load embedded roboto_bold!\n");
        if (gPS5HeaderFont == -1) gPS5HeaderFont = 0;
        if (gPS5TitleFont == -1) gPS5TitleFont = 0;
        gPS5BoldFont = 0;
    }
    if (gPS5SemiBoldFont == -1)
        gPS5SemiBoldFont = gPS5RegFont;
    if (gPS5SmallFont == -1) {
        gPS5SmallFont = 0;
    }

    int width = 128;
    int height = 128;
    int size = gsKit_texture_size_ee(width, height, GS_PSM_CT32);

    // 3. Standard Mask Texture (128x128) - Neutral 0x80 RGB for exact 1:1 PS2 GS color modulation
    gPS5MaskTex.Width = width;
    gPS5MaskTex.Height = height;
    gPS5MaskTex.PSM = GS_PSM_CT32;
    gPS5MaskTex.Filter = GS_FILTER_NEAREST;
    gPS5MaskTex.Delayed = 1;
    gPS5MaskTex.Mem = memalign(128, size);

    // 4. Inverse Mask Texture (128x128) - Neutral 0x80 RGB for seamless crystal-frame corner rounding
    gPS5InvMaskTex.Width = width;
    gPS5InvMaskTex.Height = height;
    gPS5InvMaskTex.PSM = GS_PSM_CT32;
    gPS5InvMaskTex.Filter = GS_FILTER_NEAREST;
    gPS5InvMaskTex.Delayed = 1;
    gPS5InvMaskTex.Mem = memalign(128, size);

    // 5. Hollow 9-Slice Crystal Border Texture (128x128) - Neutral 0x80 RGB
    gAeroBorderTex.Width = width;
    gAeroBorderTex.Height = height;
    gAeroBorderTex.PSM = GS_PSM_CT32;
    gAeroBorderTex.Filter = GS_FILTER_NEAREST;
    gAeroBorderTex.Delayed = 1;
    gAeroBorderTex.Mem = memalign(128, size);

    struct pixel_32 { u8 r, g, b, a; };
    struct pixel_32 *pixels = (struct pixel_32 *)gPS5MaskTex.Mem;
    struct pixel_32 *invPixels = (struct pixel_32 *)gPS5InvMaskTex.Mem;
    struct pixel_32 *borderPixels = (struct pixel_32 *)gAeroBorderTex.Mem;

    int tr = 32; // Corner radius inside 128x128 texture space
    int borderThick = 4;
    int x, y;
    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            int idx = y * width + x;

            pixels[idx].r = 0x80;
            pixels[idx].g = 0x80;
            pixels[idx].b = 0x80;

            invPixels[idx].r = 0x80;
            invPixels[idx].g = 0x80;
            invPixels[idx].b = 0x80;

            borderPixels[idx].r = 0x80;
            borderPixels[idx].g = 0x80;
            borderPixels[idx].b = 0x80;

            int dx = 0;
            int dy = 0;
            int isCorner = 0;

            if (x < tr && y < tr) {
                dx = tr - 1 - x;
                dy = tr - 1 - y;
                isCorner = 1;
            } else if (x >= width - tr && y < tr) {
                dx = x - (width - tr);
                dy = tr - 1 - y;
                isCorner = 1;
            } else if (x < tr && y >= height - tr) {
                dx = tr - 1 - x;
                dy = y - (height - tr);
                isCorner = 1;
            } else if (x >= width - tr && y >= height - tr) {
                dx = x - (width - tr);
                dy = y - (height - tr);
                isCorner = 1;
            }

            if (isCorner) {
                int dist2 = dx * dx + dy * dy;
                // Fill mask: outer radius = 32, inner AA = 30
                if (dist2 <= 900) {
                    pixels[idx].a = 0x80;
                    invPixels[idx].a = 0;
                } else if (dist2 >= 1024) {
                    pixels[idx].a = 0;
                    invPixels[idx].a = 0x80;
                } else {
                    int diff = dist2 - 900;
                    u8 aVal = (u8)(0x80 - (diff * 0x80) / 124);
                    pixels[idx].a = aVal;
                    invPixels[idx].a = 0x80 - aVal;
                }

                // Hollow rim: radius between (tr - borderThick) and tr
                {
                    int innerR = tr - borderThick;
                    int innerR2 = innerR * innerR;
                    if (dist2 >= innerR2 && dist2 <= 1024) {
                        borderPixels[idx].a = pixels[idx].a;
                    } else {
                        borderPixels[idx].a = 0;
                    }
                }
            } else {
                pixels[idx].a = 0x80;
                invPixels[idx].a = 0;
                if (x < borderThick || x >= width - borderThick || y < borderThick || y >= height - borderThick)
                    borderPixels[idx].a = 0x80;
                else
                    borderPixels[idx].a = 0;
            }
        }
    }

    initAeroProceduralTextures();
    gPS5MasksInitialized = 1;
}

void thmEnsureAeroAssets(void)
{
    initPS5MaskTextures();
}

int thmGetPS5RegFont(void)
{
    return gPS5RegFont != -1 ? gPS5RegFont : 0;
}

int thmGetPS5SmallFont(void)
{
    return gPS5SmallFont != -1 ? gPS5SmallFont : 0;
}

int thmGetPS5TitleFont(void)
{
    return gPS5TitleFont != -1 ? gPS5TitleFont : 0;
}

int thmGetPS5HeaderFont(void)
{
    return gPS5HeaderFont != -1 ? gPS5HeaderFont : 0;
}

int thmGetPS5SemiBoldFont(void)
{
    return gPS5SemiBoldFont != -1 ? gPS5SemiBoldFont : 0;
}

static void rmDrawRawQuad(GSTEXTURE *txt, int x1, int y1, int x2, int y2, int u1, int v1, int u2, int v2, u64 color)
{
    rm_quad_t q;
    q.ul.x = x1;
    q.ul.y = y1;
    q.br.x = x2;
    q.br.y = y2;
    q.color = color;
    q.txt = txt;
    q.ul.u = u1;
    q.ul.v = v1;
    q.br.u = u2;
    q.br.v = v2;
    rmDrawQuad(&q);
}

static void rmDraw9SliceRoundedRect(GSTEXTURE *txt, int x, int y, int w, int h, int r, u64 color)
{
    int R = r;
    int tw = txt->Width;
    int th = txt->Height;
    int tr = tw / 4; // Corner radius in texture coordinates (32)

    if (R > w / 2) R = w / 2;
    if (R > h / 2) R = h / 2;
    if (R < 1) R = 1;

    // 1. Scale key coordinate slices once to avoid floating point accumulated rounding gaps
    int X0 = rmScaleX(x);
    int X1 = rmScaleX(x + R);
    int X2 = rmScaleX(x + w - R);
    int X3 = rmScaleX(x + w);

    int Y0 = rmScaleY(y);
    int Y1 = rmScaleY(y + R);
    int Y2 = rmScaleY(y + h - R);
    int Y3 = rmScaleY(y + h);

    // 2. Render all 9 slices perfectly using adjacent shared-vertex boundaries
    // Top Row
    rmDrawRawQuad(txt, X0, Y0, X1, Y1, 0, 0, tr, tr, color);
    rmDrawRawQuad(txt, X1, Y0, X2, Y1, tr, 0, tw - tr, tr, color);
    rmDrawRawQuad(txt, X2, Y0, X3, Y1, tw - tr, 0, tw, tr, color);

    // Middle Row
    rmDrawRawQuad(txt, X0, Y1, X1, Y2, 0, tr, tr, th - tr, color);
    rmDrawRawQuad(txt, X1, Y1, X2, Y2, tr, tr, tw - tr, th - tr, color);
    rmDrawRawQuad(txt, X2, Y1, X3, Y2, tw - tr, tr, tw, th - tr, color);

    // Bottom Row
    rmDrawRawQuad(txt, X0, Y2, X1, Y3, 0, th - tr, tr, th, color);
    rmDrawRawQuad(txt, X1, Y2, X2, Y3, tr, th - tr, tw - tr, th, color);
    rmDrawRawQuad(txt, X2, Y2, X3, Y3, tw - tr, th - tr, tw, th, color);
}

static void rmDraw9SliceRoundedRectWide(GSTEXTURE *txt, int x, int y, int w, int h, int r, u64 color)
{
    int R = r;
    int tw = txt->Width;
    int th = txt->Height;
    int tr = tw / 4; // Corner radius in texture coordinates (32)

    if (R > w / 2) R = w / 2;
    if (R > h / 2) R = h / 2;
    if (R < 1) R = 1;

    // 1. Scale key coordinate slices once to avoid floating point accumulated rounding gaps
    int X0 = rmScaleX(rmWideScale(x));
    int X1 = rmScaleX(rmWideScale(x + R));
    int X2 = rmScaleX(rmWideScale(x + w - R));
    int X3 = rmScaleX(rmWideScale(x + w));

    int Y0 = rmScaleY(y);
    int Y1 = rmScaleY(y + R);
    int Y2 = rmScaleY(y + h - R);
    int Y3 = rmScaleY(y + h);

    // 2. Render all 9 slices perfectly using adjacent shared-vertex boundaries
    // Top Row
    rmDrawRawQuad(txt, X0, Y0, X1, Y1, 0, 0, tr, tr, color);
    rmDrawRawQuad(txt, X1, Y0, X2, Y1, tr, 0, tw - tr, tr, color);
    rmDrawRawQuad(txt, X2, Y0, X3, Y1, tw - tr, 0, tw, tr, color);

    // Middle Row
    rmDrawRawQuad(txt, X0, Y1, X1, Y2, 0, tr, tr, th - tr, color);
    rmDrawRawQuad(txt, X1, Y1, X2, Y2, tr, tr, tw - tr, th - tr, color);
    rmDrawRawQuad(txt, X2, Y1, X3, Y2, tw - tr, tr, tw, th - tr, color);

    // Bottom Row
    rmDrawRawQuad(txt, X0, Y2, X1, Y3, 0, th - tr, tr, th, color);
    rmDrawRawQuad(txt, X1, Y2, X2, Y3, tr, th - tr, tw - tr, th, color);
    rmDrawRawQuad(txt, X2, Y2, X3, Y3, tw - tr, th - tr, tw, th, color);
}

extern u8 gPS5BgColorR;
extern u8 gPS5BgColorG;
extern u8 gPS5BgColorB;
extern GSGLOBAL *gsGlobal;
extern float fRenderXOff;
extern float fRenderYOff;
extern int order;

void rmDrawRoundedRect(int x, int y, int w, int h, int r, u64 color)
{
    initPS5MaskTextures();
    rmDraw9SliceRoundedRect(&gPS5MaskTex, x, y, w, h, r, color);
}

void rmDrawRoundedRectWide(int x, int y, int w, int h, int r, u64 color)
{
    initPS5MaskTextures();
    rmDraw9SliceRoundedRectWide(&gPS5MaskTex, x, y, w, h, r, color);
}

void thmDrawAeroGlow(int cx, int cy, int w, int h, u64 color)
{
    initPS5MaskTextures();
    if (!gAeroGlowTex.Mem)
        return;

    int X0 = rmScaleX(cx - w / 2);
    int Y0 = rmScaleY(cy - h / 2);
    int X1 = rmScaleX(cx + w / 2);
    int Y1 = rmScaleY(cy + h / 2);
    rmDrawRawQuad(&gAeroGlowTex, X0, Y0, X1, Y1, 0, 0, gAeroGlowTex.Width, gAeroGlowTex.Height, color);
}

void thmDrawAeroGlassPanel(int x, int y, int w, int h, int r, u64 fillColor, u64 borderColor, int glossAlpha)
{
    initPS5MaskTextures();

    // Soft ambient shadow slightly below for floating glass depth
    rmDraw9SliceRoundedRect(&gPS5MaskTex, x + 2, y + 3, w, h, r, GS_SETREG_RGBA(0x06, 0x36, 0x62, 0x1E));

    // Translucent glass fill
    rmDraw9SliceRoundedRect(&gPS5MaskTex, x, y, w, h, r, fillColor);

    // Curved Frutiger Aero glossy gel sheen on top half
    if (glossAlpha > 0 && gAeroGlossTex.Mem && w > 8 && h > 8) {
        int gx0 = rmScaleX(x + 2);
        int gy0 = rmScaleY(y + 2);
        int gx1 = rmScaleX(x + w - 2);
        int gy1 = rmScaleY(y + h - 2);
        rmDrawRawQuad(&gAeroGlossTex, gx0, gy0, gx1, gy1, 0, 0, gAeroGlossTex.Width, gAeroGlossTex.Height,
                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, glossAlpha));
    }

    // Crisp luminous crystal glass rim
    if (gAeroBorderTex.Mem) {
        rmDraw9SliceRoundedRect(&gAeroBorderTex, x, y, w, h, r, borderColor);
    }
}

void thmDrawAeroGlassPanelWide(int x, int y, int w, int h, int r, u64 fillColor, u64 borderColor, int glossAlpha)
{
    initPS5MaskTextures();

    rmDraw9SliceRoundedRectWide(&gPS5MaskTex, x + 2, y + 4, w, h, r, GS_SETREG_RGBA(0x06, 0x36, 0x62, 0x24));
    rmDraw9SliceRoundedRectWide(&gPS5MaskTex, x, y, w, h, r, fillColor);

    if (glossAlpha > 0 && gAeroGlossTex.Mem && w > 8 && h > 8) {
        int gx0 = rmScaleX(rmWideScale(x + 2));
        int gy0 = rmScaleY(y + 2);
        int gx1 = rmScaleX(rmWideScale(x + w - 2));
        int gy1 = rmScaleY(y + h - 2);
        rmDrawRawQuad(&gAeroGlossTex, gx0, gy0, gx1, gy1, 0, 0, gAeroGlossTex.Width, gAeroGlossTex.Height,
                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, glossAlpha));
    }

    if (gAeroBorderTex.Mem) {
        rmDraw9SliceRoundedRectWide(&gAeroBorderTex, x, y, w, h, r, borderColor);
    }
}

void thmDrawAeroPill(int x, int y, int w, int h, int active)
{
    const aero_palette_t *pal = aeroGetPalette();
    int r = h / 2;
    if (r > 14) r = 14;
    if (active) {
        thmDrawAeroGlow(x + w / 2, y + h / 2, w + 22, h + 18,
                        GS_SETREG_RGBA(pal->pillGlow[0], pal->pillGlow[1], pal->pillGlow[2], 0x38));
        thmDrawAeroGlassPanel(x, y, w, h, r,
                              GS_SETREG_RGBA(pal->pillFill[0], pal->pillFill[1], pal->pillFill[2], 0x78),
                              GS_SETREG_RGBA(pal->pillRim[0], pal->pillRim[1], pal->pillRim[2], 0x7A),
                              0x52);
    } else {
        thmDrawAeroGlassPanel(x, y, w, h, r,
                              GS_SETREG_RGBA(0xE8, 0xF8, 0xFF, 0x48),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x58),
                              0x2E);
    }
}

void thmDrawAeroTextShadow(int font, int x, int y, short aligned, size_t w, size_t h, const char *text, u64 color, u64 shadowColor)
{
    fntRenderString(font, x + 1, y + 2, aligned, w, h, text, shadowColor);
    fntRenderString(font, x, y, aligned, w, h, text, color);
}

static void drawAeroWaveRibbon(float baseY, float amp, float freq, float phase, int ribbonH, u64 color)
{
    const int segs = 20;
    int i;
    float tw = (float)gAeroWaveTex.Width;
    float th = (float)gAeroWaveTex.Height;
    float halfH = (float)ribbonH * 0.5f;

    if (!gAeroWaveTex.Mem)
        return;

    gsGlobal->PrimAlphaEnable = GS_SETTING_ON;
    gsKit_set_test(gsGlobal, GS_ATEST_ON);
    gsKit_TexManager_bind(gsGlobal, &gAeroWaveTex);

    for (i = 0; i < segs; i++) {
        float t0 = (float)i / (float)segs;
        float t1 = (float)(i + 1) / (float)segs;
        float yOff0 = sinf(t0 * freq + phase) * amp;
        float yOff1 = sinf(t1 * freq + phase) * amp;
        float x0 = (float)rmScaleX((int)(t0 * (float)screenWidth)) + fRenderXOff;
        float x1 = (float)rmScaleX((int)(t1 * (float)screenWidth)) + fRenderXOff;
        float yt0 = (float)rmScaleY((int)(baseY + yOff0 - halfH)) + fRenderYOff;
        float yb0 = (float)rmScaleY((int)(baseY + yOff0 + halfH)) + fRenderYOff;
        float yt1 = (float)rmScaleY((int)(baseY + yOff1 - halfH)) + fRenderYOff;
        float yb1 = (float)rmScaleY((int)(baseY + yOff1 + halfH)) + fRenderYOff;
        float u0 = t0 * tw;
        float u1 = t1 * tw;

        gsKit_prim_quad_texture(gsGlobal, &gAeroWaveTex,
                                x0, yt0, u0, 0.0f,
                                x1, yt1, u1, 0.0f,
                                x0, yb0, u0, th,
                                x1, yb1, u1, th,
                                order, color);
        order++;
    }
}

void thmDrawAeroBackground(void)
{
    static const struct {
        float baseX;
        float baseY;
        float speedY;
        float swayAmp;
        float swayFreq;
        float phase;
        int size;
        int alpha;
    } bubbles[9] = {
        { 58.0f,  420.0f, 0.28f, 14.0f, 0.015f, 0.2f, 44, 0x58 },
        { 148.0f, 160.0f, 0.19f, 18.0f, 0.011f, 1.5f, 62, 0x48 },
        { 252.0f, 350.0f, 0.34f, 12.0f, 0.018f, 2.7f, 28, 0x62 },
        { 364.0f, 230.0f, 0.22f, 16.0f, 0.012f, 0.9f, 54, 0x4E },
        { 468.0f, 410.0f, 0.31f, 15.0f, 0.016f, 3.8f, 36, 0x5A },
        { 546.0f, 130.0f, 0.17f, 20.0f, 0.010f, 4.6f, 66, 0x44 },
        { 98.0f,  290.0f, 0.38f, 10.0f, 0.021f, 5.1f, 22, 0x64 },
        { 416.0f, 92.0f,  0.25f, 12.0f, 0.014f, 2.1f, 32, 0x5C },
        { 590.0f, 320.0f, 0.29f, 11.0f, 0.017f, 1.1f, 40, 0x54 },
    };
    float t = (float)guiFrameId * 0.022f;
    int i;

    const aero_palette_t *pal = aeroGetPalette();
    initPS5MaskTextures();
    if (gAeroLoadedPalette != gPS5AeroPalette)
        thmRebuildAeroWallpaper();

    // 1. Radiant Frutiger Aero sky-aqua-spring horizon wallpaper
    if (gAeroBgTex.Mem) {
        rmDrawRawQuad(&gAeroBgTex,
                      rmScaleX(0), rmScaleY(0),
                      rmScaleX(screenWidth), rmScaleY(screenHeight),
                      0, 0, gAeroBgTex.Width, gAeroBgTex.Height, gDefaultCol);
    } else {
        rmDrawRectPrecise(0, 0, screenWidth, screenHeight, GS_SETREG_RGBA(0x28, 0xA8, 0xEC, 0x80));
    }

    // 2. Subtle harmonic game-colored pastel aura in the sky (stays luminous & airy)
    if (gPS5ActiveTab == 0 && (gPS5BgColorR || gPS5BgColorG || gPS5BgColorB)) {
        u8 auraR = (u8)(120 + (gPS5BgColorR >> 1));
        u8 auraG = (u8)(180 + (gPS5BgColorG >> 2));
        u8 auraB = (u8)(205 + (gPS5BgColorB >> 3));
        thmDrawAeroGlow(300, 175, 420, 250, GS_SETREG_RGBA(auraR, auraG, auraB, 0x1E));
    }

    // 3. Soft sunlit sky lens flare bloom (top-right)
    thmDrawAeroGlow(515, 72, 260, 180, GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x26));

    // 4. PlayStation 2000s XMB / Aero undulating silk wave ribbons
    drawAeroWaveRibbon(245.0f, 18.0f, 4.6f, t * 0.9f, 54,
                       GS_SETREG_RGBA(pal->wave1[0], pal->wave1[1], pal->wave1[2], 0x2E));
    drawAeroWaveRibbon(290.0f, 14.0f, 3.8f, -t * 0.65f + 1.8f, 44,
                       GS_SETREG_RGBA(pal->wave2[0], pal->wave2[1], pal->wave2[2], 0x26));

    // 5. Floating glossy Frutiger Aero crystal bubbles
    if (gAeroBubbleTex.Mem) {
        int span = screenHeight + 96;
        for (i = 0; i < 9; i++) {
            float rawY = bubbles[i].baseY - ((float)guiFrameId * bubbles[i].speedY);
            float wrappedY = rawY - floorf(rawY / (float)span) * (float)span;
            if (wrappedY < 0.0f)
                wrappedY += (float)span;
            float cy = wrappedY - 48.0f;
            float cx = bubbles[i].baseX + sinf((float)guiFrameId * bubbles[i].swayFreq + bubbles[i].phase) * bubbles[i].swayAmp;
            int half = bubbles[i].size / 2;
            int X0 = rmScaleX((int)cx - half);
            int Y0 = rmScaleY((int)cy - half);
            int X1 = rmScaleX((int)cx + half);
            int Y1 = rmScaleY((int)cy + half);

            rmDrawRawQuad(&gAeroBubbleTex, X0, Y0, X1, Y1, 0, 0,
                          gAeroBubbleTex.Width, gAeroBubbleTex.Height,
                          GS_SETREG_RGBA(0x80, 0x80, 0x80, bubbles[i].alpha));
        }
    }

    // 6. Cute twinkling Y2K / Frutiger Aero 4-point lens sparkle stars
    if (gAeroSparkleTex.Mem) {
        static const struct {
            int x;
            int y;
            int size;
            float freq;
            float phase;
            u8 r, g, b;
        } sparkles[7] = {
            { 86,  112, 22, 0.045f, 0.4f, 0xFF, 0xFF, 0xFF },
            { 196, 86,  16, 0.062f, 1.9f, 0xCC, 0xFF, 0xFA },
            { 334, 102, 20, 0.051f, 3.1f, 0xFF, 0xFF, 0xFF },
            { 478, 96,  26, 0.039f, 0.8f, 0xFF, 0xFA, 0xDC },
            { 542, 186, 18, 0.058f, 4.2f, 0xD0, 0xF8, 0xFF },
            { 118, 246, 18, 0.048f, 2.5f, 0xC8, 0xFF, 0xE6 },
            { 496, 260, 20, 0.053f, 5.4f, 0xFF, 0xFF, 0xFF },
        };
        for (i = 0; i < 7; i++) {
            float tw = 0.5f + 0.5f * sinf((float)guiFrameId * sparkles[i].freq + sparkles[i].phase);
            int alpha = (int)(18.0f + tw * tw * 92.0f);
            int half = (int)((float)(sparkles[i].size / 2) * (0.78f + tw * 0.30f));
            int X0 = rmScaleX(sparkles[i].x - half);
            int Y0 = rmScaleY(sparkles[i].y - half);
            int X1 = rmScaleX(sparkles[i].x + half);
            int Y1 = rmScaleY(sparkles[i].y + half);
            rmDrawRawQuad(&gAeroSparkleTex, X0, Y0, X1, Y1, 0, 0,
                          gAeroSparkleTex.Width, gAeroSparkleTex.Height,
                          GS_SETREG_RGBA(sparkles[i].r, sparkles[i].g, sparkles[i].b, alpha));
        }
    }
}

void thmDrawAeroScreensaver(void)
{
    // CRT-Friendly 2000s Frutiger Aero Bubble & Drifting Clock Screensaver
    // Uses deep nocturnal colors + continuous motion so NO phosphor pixel stays static on CRT TVs!
    static const struct {
        float baseX;
        float baseY;
        float speedY;
        float swayAmp;
        float swayFreq;
        float phase;
        int size;
        int alpha;
    } ssBubbles[14] = {
        {  48.0f, 420.0f, 0.34f, 18.0f, 0.014f, 0.1f, 58, 0x52 },
        { 112.0f, 190.0f, 0.24f, 22.0f, 0.011f, 1.3f, 82, 0x42 },
        { 178.0f, 340.0f, 0.42f, 15.0f, 0.018f, 2.5f, 36, 0x5A },
        { 244.0f, 120.0f, 0.28f, 20.0f, 0.012f, 0.7f, 68, 0x4A },
        { 312.0f, 460.0f, 0.38f, 16.0f, 0.016f, 3.4f, 44, 0x54 },
        { 378.0f, 260.0f, 0.21f, 24.0f, 0.010f, 4.1f, 92, 0x3C },
        { 442.0f, 390.0f, 0.36f, 14.0f, 0.019f, 5.2f, 48, 0x50 },
        { 508.0f, 150.0f, 0.26f, 20.0f, 0.013f, 1.9f, 74, 0x44 },
        { 572.0f, 310.0f, 0.32f, 16.0f, 0.015f, 2.9f, 52, 0x4E },
        {  82.0f, 280.0f, 0.48f, 12.0f, 0.022f, 3.8f, 26, 0x5E },
        { 214.0f, 480.0f, 0.45f, 13.0f, 0.020f, 0.6f, 30, 0x5A },
        { 348.0f,  90.0f, 0.44f, 11.0f, 0.021f, 4.7f, 28, 0x5C },
        { 480.0f, 220.0f, 0.40f, 14.0f, 0.017f, 1.5f, 34, 0x56 },
        { 594.0f, 440.0f, 0.30f, 18.0f, 0.012f, 5.8f, 62, 0x48 },
    };
    static int lastClockFrame = -999;
    static char clockText[16] = "PS2 AERO";
    static float badgeX = 220.0f;
    static float badgeY = 190.0f;
    static float badgeVx = 0.68f;
    static float badgeVy = 0.44f;

    const aero_palette_t *pal = aeroGetPalette();
    float t = (float)guiFrameId * 0.016f;
    int i;

    initPS5MaskTextures();

    // Update PS2 hardware clock at most once per second (never spam CDVD SIF RPC)
    if (guiFrameId - lastClockFrame >= 60 || guiFrameId < lastClockFrame) {
        sceCdCLOCK clk;
        lastClockFrame = guiFrameId;
        if (sceCdReadClock(&clk) != 0 && clk.stat == 0) {
            int hh = ((clk.hour >> 4) * 10) + (clk.hour & 0x0F);
            int mm = ((clk.minute >> 4) * 10) + (clk.minute & 0x0F);
            int ss = ((clk.second >> 4) * 10) + (clk.second & 0x0F);
            if (hh >= 0 && hh <= 23 && mm >= 0 && mm <= 59 && ss >= 0 && ss <= 59)
                snprintf(clockText, sizeof(clockText), "%02d:%02d:%02d", hh, mm, ss);
        }
    }

    // 1. Deep CRT-safe nocturnal ocean backdrop
    rmDrawRectPrecise(0, 0, screenWidth, screenHeight,
                      GS_SETREG_RGBA(pal->ssDark[0], pal->ssDark[1], pal->ssDark[2], 0x80));

    // 2. Slow drifting ambient underwater caustics (moves continuously across screen)
    {
        int g1x = 320 + (int)(sinf(t * 0.45f) * 180.0f);
        int g1y = 220 + (int)(cosf(t * 0.35f) * 110.0f);
        int g2x = 320 + (int)(cosf(t * 0.38f + 1.6f) * 190.0f);
        int g2y = 240 + (int)(sinf(t * 0.42f + 2.4f) * 120.0f);
        thmDrawAeroGlow(g1x, g1y, 380, 260,
                        GS_SETREG_RGBA(pal->ssGlow[0], pal->ssGlow[1], pal->ssGlow[2], 0x18));
        thmDrawAeroGlow(g2x, g2y, 320, 220,
                        GS_SETREG_RGBA(pal->pillGlow[0], pal->pillGlow[1], pal->pillGlow[2], 0x12));
    }

    // 3. Soft dim silk wave ribbons
    drawAeroWaveRibbon(220.0f + sinf(t * 0.3f) * 30.0f, 20.0f, 4.2f, t * 0.7f, 48,
                       GS_SETREG_RGBA(pal->wave1[0], pal->wave1[1], pal->wave1[2], 0x16));
    drawAeroWaveRibbon(285.0f + cosf(t * 0.25f) * 28.0f, 16.0f, 3.5f, -t * 0.55f + 2.1f, 40,
                       GS_SETREG_RGBA(pal->wave2[0], pal->wave2[1], pal->wave2[2], 0x14));

    // 4. 14 floating glossy 2000s soap bubbles
    if (gAeroBubbleTex.Mem) {
        int span = screenHeight + 128;
        for (i = 0; i < 14; i++) {
            float rawY = ssBubbles[i].baseY - ((float)guiFrameId * ssBubbles[i].speedY);
            float wrappedY = rawY - floorf(rawY / (float)span) * (float)span;
            if (wrappedY < 0.0f)
                wrappedY += (float)span;
            float cy = wrappedY - 64.0f;
            float cx = ssBubbles[i].baseX + sinf((float)guiFrameId * ssBubbles[i].swayFreq + ssBubbles[i].phase) * ssBubbles[i].swayAmp;
            int half = ssBubbles[i].size / 2;
            int X0 = rmScaleX((int)cx - half);
            int Y0 = rmScaleY((int)cy - half);
            int X1 = rmScaleX((int)cx + half);
            int Y1 = rmScaleY((int)cy + half);

            rmDrawRawQuad(&gAeroBubbleTex, X0, Y0, X1, Y1, 0, 0,
                          gAeroBubbleTex.Width, gAeroBubbleTex.Height,
                          GS_SETREG_RGBA(pal->ssBubble[0], pal->ssBubble[1], pal->ssBubble[2], ssBubbles[i].alpha));
        }
    }

    // 5. Gentle twinkling Y2K stars drifting smoothly
    if (gAeroSparkleTex.Mem) {
        for (i = 0; i < 9; i++) {
            float fi = (float)i;
            int sx = 64 + (int)((fi * 61.0f + sinf(t * 0.28f + fi * 1.3f) * 48.0f));
            int sy = 56 + (int)(fmodf(fi * 47.0f + (float)guiFrameId * 0.14f, 360.0f));
            float tw = 0.5f + 0.5f * sinf((float)guiFrameId * (0.038f + fi * 0.004f) + fi * 1.7f);
            int alpha = (int)(10.0f + tw * tw * 64.0f);
            int half = 7 + (int)(tw * 5.0f);
            rmDrawRawQuad(&gAeroSparkleTex,
                          rmScaleX(sx - half), rmScaleY(sy - half),
                          rmScaleX(sx + half), rmScaleY(sy + half),
                          0, 0, gAeroSparkleTex.Width, gAeroSparkleTex.Height,
                          GS_SETREG_RGBA(pal->wave1[0], pal->wave1[1], pal->wave1[2], alpha));
        }
    }

    // 6. Smooth DVD-style drifting Aero glass clock + spinning PS2 optical mini-disc (zero static pixels!)
    {
        int bw = 206;
        int bh = 72;
        badgeX += badgeVx;
        badgeY += badgeVy;
        if (badgeX < 44.0f) { badgeX = 44.0f; badgeVx = fabsf(badgeVx); }
        if (badgeX + bw > (float)(screenWidth - 44)) { badgeX = (float)(screenWidth - 44 - bw); badgeVx = -fabsf(badgeVx); }
        if (badgeY < 36.0f) { badgeY = 36.0f; badgeVy = fabsf(badgeVy); }
        if (badgeY + bh > (float)(screenHeight - 40)) { badgeY = (float)(screenHeight - 40 - bh); badgeVy = -fabsf(badgeVy); }

        int bx = (int)badgeX;
        int by = (int)badgeY;
        thmDrawAeroGlassPanel(bx, by, bw, bh, 18,
                              GS_SETREG_RGBA(pal->ssGlow[0], pal->ssGlow[1], pal->ssGlow[2], 0x26),
                              GS_SETREG_RGBA(pal->pillRim[0], pal->pillRim[1], pal->pillRim[2], 0x42),
                              0x24);
        if (gAeroDiscTex.Mem) {
            rmDrawRotatedPixmap(&gAeroDiscTex, bx + 36, by + bh / 2, 42, 42,
                                (float)guiFrameId * 0.025f, GS_SETREG_RGBA(0x70, 0x70, 0x70, 0x6C));
        }
        fntRenderString(gPS5HeaderFont, bx + 68, by + 26, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, clockText,
                        AERO_FONT_RGBA(0xD8, 0xF4, 0xFF, 0x6E));
        fntRenderString(gPS5SmallFont, bx + 68, by + 50, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "PS2 Aero | Any key",
                        AERO_FONT_RGBA(pal->wave1[0], pal->wave1[1], pal->wave1[2], 0x52));
    }
}

void rmDrawRoundedCover(GSTEXTURE *cover, int x, int y, int w, int h, int r)
{
    initPS5MaskTextures();
    cover->Filter = GS_FILTER_LINEAR;

    // Calculate aspect ratio of the cover image (defaulting to a 0.73 portrait DVD case)
    float imgAspect = 0.73f;
    if (cover->Width > 0 && cover->Height > 0) {
        float nativeAspect = (float)cover->Width / (float)cover->Height;
        if (nativeAspect < 1.0f) {
            imgAspect = nativeAspect;
        }
    }

    float x_draw = (float)x;
    float y_draw = (float)y;
    float w_draw = (float)w;
    float h_draw = (float)h;

    if (imgAspect < 1.0f) {
        w_draw = (float)h * imgAspect;
        x_draw = (float)x + ((float)w - w_draw) / 2.0f;
    } else if (imgAspect > 1.0f) {
        h_draw = (float)w / imgAspect;
        y_draw = (float)y + ((float)h - h_draw) / 2.0f;
    }

    // Glossy Frutiger Aero crystal bezel behind cover (eliminates black corners!)
    thmDrawAeroGlassPanelWide((int)x_draw - 4, (int)y_draw - 4, (int)w_draw + 8, (int)h_draw + 8, r + 2,
                              GS_SETREG_RGBA(0xEE, 0xFA, 0xFF, 0x7A),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80),
                              0x22);

    int X0 = rmScaleX(rmWideScale((int)x_draw));
    int X3 = rmScaleX(rmWideScale((int)(x_draw + w_draw)));
    int Y0 = rmScaleY((int)y_draw);
    int Y3 = rmScaleY((int)(y_draw + h_draw));

    if ((cover->PSM == GS_PSM_CT32) || (cover->Clut && cover->ClutPSM == GS_PSM_CT32)) {
        gsGlobal->PrimAlphaEnable = GS_SETTING_ON;
        gsKit_set_test(gsGlobal, GS_ATEST_ON);
    } else {
        gsGlobal->PrimAlphaEnable = GS_SETTING_OFF;
        gsKit_set_test(gsGlobal, GS_ATEST_OFF);
    }

    gsKit_TexManager_bind(gsGlobal, cover);
    gsKit_prim_sprite_texture(gsGlobal, cover,
                              X0 + fRenderXOff, Y0 + fRenderYOff,
                              0, 0,
                              X3 + fRenderXOff, Y3 + fRenderYOff,
                              cover->Width, cover->Height, order, gDefaultCol);
    order++;

    // Round inner cover corners seamlessly to match the pearl-white crystal bezel
    {
        int R = r > 6 ? 6 : r;
        int tw = gPS5InvMaskTex.Width;
        int th = gPS5InvMaskTex.Height;
        int tr = tw / 4;
        int X1 = rmScaleX(rmWideScale((int)(x_draw + R)));
        int X2 = rmScaleX(rmWideScale((int)(x_draw + w_draw - R)));
        int Y1 = rmScaleY((int)(y_draw + R));
        int Y2 = rmScaleY((int)(y_draw + h_draw - R));
        u64 bezelCol = GS_SETREG_RGBA(0xEE, 0xFA, 0xFF, 0x80);

        rmDrawRawQuad(&gPS5InvMaskTex, X0, Y0, X1, Y1, 0, 0, tr, tr, bezelCol);
        rmDrawRawQuad(&gPS5InvMaskTex, X2, Y0, X3, Y1, tw - tr, 0, tw, tr, bezelCol);
        rmDrawRawQuad(&gPS5InvMaskTex, X0, Y2, X1, Y3, 0, th - tr, tr, th, bezelCol);
        rmDrawRawQuad(&gPS5InvMaskTex, X2, Y2, X3, Y3, tw - tr, th - tr, tw, th, bezelCol);
    }

    // Subtle curved jewel-case glass reflection over cover
    if (gAeroGlossTex.Mem) {
        rmDrawRawQuad(&gAeroGlossTex, X0, Y0, X3, Y3, 0, 0, gAeroGlossTex.Width, gAeroGlossTex.Height,
                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x20));
    }
}

static void rmDrawRoundedBoxCoverWide(GSTEXTURE *texture, int x, int y, int w, int h, int r, int isHero)
{
    int X0, X1, X2, X3;
    int Y0, Y1, Y2, Y3;
    int tw, th, tr;
    u64 maskColor = GS_SETREG_RGBA(0xF0, 0xFB, 0xFF, 0x80);

    if (!texture || !texture->Mem || texture->Width <= 0 || texture->Height <= 0 || w <= 0 || h <= 0)
        return;

    initPS5MaskTextures();
    texture->Filter = GS_FILTER_LINEAR;

    if (r > h / 2)
        r = h / 2;
    if (r > 7)
        r = 7;

    X0 = rmScaleX(rmWideScale(x));
    X1 = rmScaleX(rmWideScale(x + r));
    X2 = rmScaleX(rmWideScale(x + w - r));
    X3 = rmScaleX(rmWideScale(x + w));
    Y0 = rmScaleY(y);
    Y1 = rmScaleY(y + r);
    Y2 = rmScaleY(y + h - r);
    Y3 = rmScaleY(y + h);

    // CRITICAL for PS2 GS: 24-bit RGB covers (GS_PSM_CT24) have alpha=0x00 and get discarded if GS_ATEST_ON!
    if ((texture->PSM == GS_PSM_CT32) || (texture->Clut && texture->ClutPSM == GS_PSM_CT32)) {
        gsGlobal->PrimAlphaEnable = GS_SETTING_ON;
        gsKit_set_test(gsGlobal, GS_ATEST_ON);
    } else {
        gsGlobal->PrimAlphaEnable = GS_SETTING_OFF;
        gsKit_set_test(gsGlobal, GS_ATEST_OFF);
    }

    // If cover is portrait (e.g. 140x200 OPL Manager DVD box), draw full edge-to-edge portrait box!
    // If cover is square/landscape (e.g. 125x125 from ps2api), frame it 1:1 un-stretched inside a
    // classic PlayStation 2 DVD crystal case header + glossy footer band!
    if (texture->Height * 100 >= texture->Width * 115) {
        gsKit_TexManager_bind(gsGlobal, texture);
        gsKit_prim_sprite_texture(gsGlobal, texture,
                                  X0 + fRenderXOff, Y0 + fRenderYOff,
                                  0.0f, 0.0f,
                                  X3 + fRenderXOff, Y3 + fRenderYOff,
                                  (float)texture->Width, (float)texture->Height, order, gDefaultCol);
        order++;
    } else {
        int headerH = isHero ? 20 : 14;
        int artH = (w * texture->Height) / texture->Width;
        int artY;
        int AY0, AY3;

        if (artH > h - headerH)
            artH = h - headerH;
        artY = y + headerH + (h - headerH - artH) / 2;

        // Translucent 2000s PlayStation 2 blue-crystal case backdrop + classic top banner
        rmDrawRect(rmWideScale(x), y, rmWideScale(w), h, GS_SETREG_RGBA(0x0A, 0x38, 0x72, 0x7A));
        rmDrawRect(rmWideScale(x), y, rmWideScale(w), headerH, GS_SETREG_RGBA(0x04, 0x1E, 0x48, 0x80));
        rmDrawRect(rmWideScale(x), y + headerH - 2, rmWideScale(w), 2, GS_SETREG_RGBA(0x38, 0xB8, 0xFF, 0x78));
        fntRenderString(gPS5SmallFont, rmWideScale(x + w / 2), y + headerH / 2,
                        ALIGN_CENTER | ALIGN_VCENTER, 0, 0, isHero ? "PlayStation 2" : "PS2",
                        AERO_FONT_RGBA(0xE8, 0xF8, 0xFF, 0x80));

        if ((texture->PSM == GS_PSM_CT32) || (texture->Clut && texture->ClutPSM == GS_PSM_CT32)) {
            gsGlobal->PrimAlphaEnable = GS_SETTING_ON;
            gsKit_set_test(gsGlobal, GS_ATEST_ON);
        } else {
            gsGlobal->PrimAlphaEnable = GS_SETTING_OFF;
            gsKit_set_test(gsGlobal, GS_ATEST_OFF);
        }

        AY0 = rmScaleY(artY);
        AY3 = rmScaleY(artY + artH);
        gsKit_TexManager_bind(gsGlobal, texture);
        gsKit_prim_sprite_texture(gsGlobal, texture,
                                  X0 + fRenderXOff, AY0 + fRenderYOff,
                                  0.0f, 0.0f,
                                  X3 + fRenderXOff, AY3 + fRenderYOff,
                                  (float)texture->Width, (float)texture->Height, order, gDefaultCol);
        order++;
    }

    // Subtle 2000s crystal DVD case spine hinge gleam on the left edge
    rmDrawRect(rmWideScale(x + 2), y + 3, rmWideScale(3), h - 6,
               GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, isHero ? 0x26 : 0x18));
    rmDrawRect(rmWideScale(x + 5), y + 3, rmWideScale(1), h - 6,
               GS_SETREG_RGBA(0x06, 0x2A, 0x52, isHero ? 0x20 : 0x14));

    tw = gPS5InvMaskTex.Width;
    th = gPS5InvMaskTex.Height;
    tr = tw / 4;

    rmDrawRawQuad(&gPS5InvMaskTex, X0, Y0, X1, Y1, 0, 0, tr, tr, maskColor);
    rmDrawRawQuad(&gPS5InvMaskTex, X2, Y0, X3, Y1, tw - tr, 0, tw, tr, maskColor);
    rmDrawRawQuad(&gPS5InvMaskTex, X0, Y2, X1, Y3, 0, th - tr, tr, th, maskColor);
    rmDrawRawQuad(&gPS5InvMaskTex, X2, Y2, X3, Y3, tw - tr, th - tr, tw, th, maskColor);

    if (gAeroGlossTex.Mem) {
        rmDrawRawQuad(&gAeroGlossTex, X0, Y0, X3, Y3, 0, 0, gAeroGlossTex.Width, gAeroGlossTex.Height,
                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, isHero ? 0x22 : 0x18));
    }
}

static int ps5CarouselBoxWidthForHeight(int height)
{
    int aspectWidth = rmGetAspectWidth();
    extern int gVMode;

    // Standard PS2 DVD case portrait aspect ratio is ~0.71 (140x200 / 135x190mm)
    int boxW = (height * 71 + 50) / 100;

    if (aspectWidth <= 0)
        return boxW;

    if (gVMode == 10 || gVMode == 11)
        return (boxW * 78 + 50) / 100;

    if (gVMode == 0)
        return (boxW * 104 + 50) / 100;

    return (boxW * 4 + (aspectWidth / 2)) / aspectWidth;
}

static int ps5CarouselSquareWidthForHeight(int height)
{
    return ps5CarouselBoxWidthForHeight(height);
}

int gPS5SettingsPage = 0; // 0 = Main Settings list, 1 = Display Settings sub-menu
int gPS5SettingsSel = 0;

#define PS5_SMB_SETTINGS_COUNT 11

int gPS5TempVMode = 0;
int gPS5SubSel = 7;
unsigned int gPS5SaveNotifyFrame = 0; // Frame timing for toast popup
unsigned int gPS5SaveBusyFrame = 0;
unsigned int gPS5RefreshBusyFrame = 0;

typedef struct {
    char gameTitle[64];
    char cleanName[64]; char startup[32];
    int state; // 0 = idle, 1 = downloading, 2 = done, 3 = failed
    u8 cardR, cardG, cardB;
    u8 bgR, bgG, bgB;
    int hasColor;
    void *threadStack;
    char coverPath[256];
    GSTEXTURE coverTex;
    int hasTex; // 0 = not loaded, 1 = loaded, -1 = load failed
    char logoPath[256];
    GSTEXTURE logoTex;
    int hasLogoTex; // 0 = not loaded, 1 = loaded, -1 = load failed
    char devicePrefix[32];
    unsigned int lastCoverFrame;
    unsigned int lastLogoFrame;
    u8 resolveTried;
} net_req_t;

#define NET_CACHE_INITIAL_CAPACITY 64
#define PS5_TEXTURE_KEEP_FRAMES 18000
#define PS5_MAX_TEXTURE_LOADS_PER_FRAME 4
#define PS5_LOGO_LOAD_DELAY_FRAMES 36
#define PS5_TEX_LOADING -2
#define PS5_TEX_LOAD_TIMEOUT_FRAMES 900
static net_req_t *gNetCache = NULL;
static int gNetCacheCount = 0;
static int gNetCacheCapacity = 0;
static unsigned int gPS5TextureFrame = 0;
static int gPS5TextureLoadsThisFrame = 0;
static unsigned int gPS5CacheGeneration = 1;
int gPS5CarouselNavInterrupt = 0;
volatile int gPS5LaunchingGame = 0;
static item_list_t *gPS5ArtworkResolveList = NULL;
static int gPS5ArtworkResolveSourceId = -1;
static int gPS5ArtworkResolveCacheIndex = -1;
static unsigned int gPS5ArtworkResolveGeneration = 0;
static volatile int gPS5ArtworkResolveRunning = 0;
static volatile int gPS5ArtworkResolveDirty = 0;
static volatile int gPS5AsyncTexRunning = 0;
static volatile int gPS5AsyncTexDone = 0;
static int gPS5AsyncTexCacheIndex = -1;
static int gPS5AsyncTexIsLogo = 0;
static unsigned int gPS5AsyncTexGeneration = 0;
static unsigned int gPS5AsyncTexStartFrame = 0;
static int gPS5AsyncTexResult = -1;
static char gPS5AsyncTexPath[256];
static GSTEXTURE gPS5AsyncTex;
static u8 gPS5AsyncTexStack[64 * 1024] ALIGNED(16);
static s32 gPS5AsyncTexThreadId = -1;
static char gNetDebugMsg[256] = "Net Status: System ready.";

extern void *_gp;
extern void *focus_png;

static void clearNetCache(void);
static void findBuiltInCoverForGame(const char *gameTitle, char *matchedPath, int maxLen);

static GSTEXTURE gPS5FocusPointerTex;
static int gPS5FocusPointerLoaded = 0;

static GSTEXTURE *getPS5FocusPointerTexture(void)
{
    GSTEXTURE *themeFocus = thmGetTexture(FOCUS_ICON);
    if (themeFocus && themeFocus->Mem)
        return themeFocus;

    if (!gPS5FocusPointerLoaded) {
        memset(&gPS5FocusPointerTex, 0, sizeof(GSTEXTURE));
        if (texLoadMem(&gPS5FocusPointerTex, &focus_png) >= 0)
            gPS5FocusPointerLoaded = 1;
        else
            gPS5FocusPointerLoaded = -1;
    }

    return gPS5FocusPointerLoaded == 1 ? &gPS5FocusPointerTex : NULL;
}

void drawPS5FocusPointer(int x, int y)
{
    GSTEXTURE *focusTex = getPS5FocusPointerTexture();
    if (focusTex && focusTex->Mem)
        rmDrawPixmap(focusTex, x, y, ALIGN_LEFT | ALIGN_VCENTER, 16, 16, 1, GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80));
}

static void ps5BuildDeviceAssetPath(char *dst, int dstSize, const char *devicePrefix, const char *folder, const char *startup, const char *suffix)
{
    char prefix[128];
    int len;

    if (dst == NULL || dstSize <= 0)
        return;
    dst[0] = '\0';

    if (startup == NULL || startup[0] == '\0')
        return;

    if (devicePrefix != NULL && devicePrefix[0] != '\0') {
        strncpy(prefix, devicePrefix, sizeof(prefix) - 1);
        prefix[sizeof(prefix) - 1] = '\0';
    } else {
        strcpy(prefix, "mass0:");
    }

    len = strlen(prefix);
    while (len > 0 && (prefix[len - 1] == '/' || prefix[len - 1] == '\\')) {
        prefix[--len] = '\0';
    }

    if (strncasecmp(prefix, "smb", 3) == 0) {
        if (len > 0 && prefix[len - 1] == ':')
            snprintf(dst, dstSize, "%s%s\\%s_%s", prefix, folder, startup, suffix);
        else
            snprintf(dst, dstSize, "%s\\%s\\%s_%s", prefix, folder, startup, suffix);
    } else if (strncasecmp(prefix, "pfs", 3) == 0) {
        if (len > 0 && prefix[len - 1] == ':')
            snprintf(dst, dstSize, "%s%s/%s_%s", prefix, folder, startup, suffix);
        else
            snprintf(dst, dstSize, "%s/%s/%s_%s", prefix, folder, startup, suffix);
    } else {
        if (len > 0 && prefix[len - 1] == ':')
            snprintf(dst, dstSize, "%s/%s/%s_%s", prefix, folder, startup, suffix);
        else
            snprintf(dst, dstSize, "%s/%s/%s_%s", prefix, folder, startup, suffix);
    }
}

static int loadPS5CoverTexture(GSTEXTURE *texture, const char *path)
{
    char pathNoExt[256];
    char altPath[256];
    char *pDot;
    char *pSlash;
    int i;

    if (!strncmp(path, "embedded:", 9)) {
        const char *coverName = path + 9;
        for (i = 0; i < gPS5CoverAssetCount; i++) {
            if (!strcmp(gPS5CoverAssets[i].name, coverName))
                return texLoadMem(texture, gPS5CoverAssets[i].png);
        }
        return -1;
    }

    strncpy(pathNoExt, path, sizeof(pathNoExt) - 1);
    pathNoExt[sizeof(pathNoExt) - 1] = '\0';

    // Only strip actual image extensions (never chop PS2 serial dots like SLUS_209.46_COV!)
    pDot = strrchr(pathNoExt, '.');
    pSlash = strrchr(pathNoExt, '/');
    {
        char *pBack = strrchr(pathNoExt, '\\');
        if (pBack > pSlash)
            pSlash = pBack;
    }
    if (pDot != NULL && (pSlash == NULL || pDot > pSlash)) {
        if (strcasecmp(pDot, ".png") == 0 || strcasecmp(pDot, ".jpg") == 0 || strcasecmp(pDot, ".jpeg") == 0)
            *pDot = '\0';
    }

    if (texDiscoverLoad(texture, pathNoExt, -1) >= 0)
        return 0;

    // Fallback 1: toggle "dev:/ART" vs "dev:ART" for mass/pfs drivers
    {
        char *colon = strchr(pathNoExt, ':');
        if (colon != NULL && strncasecmp(pathNoExt, "smb", 3) != 0) {
            if (colon[1] == '/') {
                int headLen = (int)(colon - pathNoExt) + 1;
                snprintf(altPath, sizeof(altPath), "%.*s%s", headLen, pathNoExt, colon + 2);
                if (texDiscoverLoad(texture, altPath, -1) >= 0)
                    return 0;
            } else if (colon[1] != '\0') {
                int headLen = (int)(colon - pathNoExt) + 1;
                snprintf(altPath, sizeof(altPath), "%.*s/%s", headLen, pathNoExt, colon + 1);
                if (texDiscoverLoad(texture, altPath, -1) >= 0)
                    return 0;
            }
        }
    }

    // Fallback 2: if _COV is missing, try _COV2 (back cover) before giving up
    {
        int len = strlen(pathNoExt);
        if (len > 4 && strcasecmp(pathNoExt + len - 4, "_COV") == 0 && len + 2 < (int)sizeof(altPath)) {
            snprintf(altPath, sizeof(altPath), "%s2", pathNoExt);
            if (texDiscoverLoad(texture, altPath, -1) >= 0)
                return 0;
        }
    }

    return -1;
}

static void unloadPS5CoverTexture(net_req_t *entry)
{
    if (entry && entry->hasTex == 1) {
        rmUnloadTexture(&entry->coverTex);
        texFree(&entry->coverTex);
        entry->hasTex = 0;
    }
}

static void unloadPS5LogoTexture(net_req_t *entry)
{
    if (entry && entry->hasLogoTex == 1) {
        rmUnloadTexture(&entry->logoTex);
        texFree(&entry->logoTex);
        entry->hasLogoTex = 0;
    }
}

static void ps5FreeLoadedTexture(GSTEXTURE *texture)
{
    if (texture != NULL && texture->Mem != NULL) {
        rmUnloadTexture(texture);
        texFree(texture);
        memset(texture, 0, sizeof(GSTEXTURE));
    }
}

static void ps5LoadTextureTask(void)
{
    memset(&gPS5AsyncTex, 0, sizeof(gPS5AsyncTex));
    gPS5AsyncTexResult = loadPS5CoverTexture(&gPS5AsyncTex, gPS5AsyncTexPath);
    gPS5AsyncTexDone = 1;
    gPS5AsyncTexRunning = 0;
}

static void ps5LoadTextureThread(void *arg)
{
    ps5LoadTextureTask();
    ExitDeleteThread();
}

static void ps5CompleteAsyncTextureLoad(void)
{
    net_req_t *entry;
    int stale;

    if (!gPS5AsyncTexDone)
        return;

    stale = gPS5AsyncTexGeneration != gPS5CacheGeneration ||
            gPS5AsyncTexCacheIndex < 0 ||
            gPS5AsyncTexCacheIndex >= gNetCacheCount;

    if (!stale) {
        entry = &gNetCache[gPS5AsyncTexCacheIndex];
        if (gPS5AsyncTexIsLogo) {
            if (gPS5AsyncTexResult >= 0) {
                entry->logoTex = gPS5AsyncTex;
                entry->hasLogoTex = 1;
            } else {
                entry->hasLogoTex = -1;
            }
        } else {
            if (gPS5AsyncTexResult >= 0) {
                entry->coverTex = gPS5AsyncTex;
                entry->hasTex = 1;
            } else {
                char builtInPath[256];
                findBuiltInCoverForGame(entry->gameTitle, builtInPath, sizeof(builtInPath));
                if (builtInPath[0] != '\0' && strncmp(entry->coverPath, "embedded:", 9) != 0) {
                    strncpy(entry->coverPath, builtInPath, sizeof(entry->coverPath) - 1);
                    entry->coverPath[sizeof(entry->coverPath) - 1] = '\0';
                    entry->hasTex = 0;
                } else {
                    entry->hasTex = -1;
                }
            }
        }
    } else if (gPS5AsyncTexResult >= 0) {
        ps5FreeLoadedTexture(&gPS5AsyncTex);
    }

    memset(&gPS5AsyncTex, 0, sizeof(gPS5AsyncTex));
    gPS5AsyncTexPath[0] = '\0';
    gPS5AsyncTexCacheIndex = -1;
    gPS5AsyncTexDone = 0;
    gPS5AsyncTexRunning = 0;
    gPS5AsyncTexThreadId = -1;
}

static int ps5QueueTextureLoad(net_req_t *entry, int isLogo)
{
    int idx;
    int *state;
    const char *path;

    if (entry == NULL || gPS5LaunchingGame || gPS5AsyncTexRunning || gPS5AsyncTexDone)
        return 0;

    idx = entry - gNetCache;
    if (idx < 0 || idx >= gNetCacheCount)
        return 0;

    state = isLogo ? &entry->hasLogoTex : &entry->hasTex;
    path = isLogo ? entry->logoPath : entry->coverPath;
    if (*state != 0 || path == NULL || path[0] == '\0')
        return 0;

    strncpy(gPS5AsyncTexPath, path, sizeof(gPS5AsyncTexPath) - 1);
    gPS5AsyncTexPath[sizeof(gPS5AsyncTexPath) - 1] = '\0';
    gPS5AsyncTexCacheIndex = idx;
    gPS5AsyncTexIsLogo = isLogo;
    gPS5AsyncTexGeneration = gPS5CacheGeneration;
    gPS5AsyncTexStartFrame = gPS5TextureFrame;
    gPS5AsyncTexResult = -1;
    gPS5AsyncTexDone = 0;
    gPS5AsyncTexRunning = 1;

    {
        ee_thread_t thread;
        memset(&thread, 0, sizeof(thread));
        thread.attr = 0;
        thread.stack_size = sizeof(gPS5AsyncTexStack);
        thread.gp_reg = &_gp;
        thread.func = &ps5LoadTextureThread;
        thread.stack = gPS5AsyncTexStack;
        thread.initial_priority = 31;
        gPS5AsyncTexThreadId = CreateThread(&thread);
    }

    if (gPS5AsyncTexThreadId < 0 || StartThread(gPS5AsyncTexThreadId, NULL) < 0) {
        gPS5AsyncTexRunning = 0;
        gPS5AsyncTexCacheIndex = -1;
        *state = 0;
        gPS5AsyncTexThreadId = -1;
        gPS5AsyncTexPath[0] = '\0';
        return 0;
    }

    *state = PS5_TEX_LOADING;
    return 1;
}

static void ps5RecoverTimedOutTextureLoad(void)
{
    net_req_t *entry;
    int *state;

    if (!gPS5AsyncTexRunning || gPS5AsyncTexDone)
        return;

    if (gPS5TextureFrame - gPS5AsyncTexStartFrame < PS5_TEX_LOAD_TIMEOUT_FRAMES)
        return;

    if (gPS5AsyncTexGeneration == gPS5CacheGeneration &&
        gPS5AsyncTexCacheIndex >= 0 &&
        gPS5AsyncTexCacheIndex < gNetCacheCount) {
        entry = &gNetCache[gPS5AsyncTexCacheIndex];
        state = gPS5AsyncTexIsLogo ? &entry->hasLogoTex : &entry->hasTex;
        if (*state == PS5_TEX_LOADING)
            *state = 0;
    }

    gPS5AsyncTexStartFrame = gPS5TextureFrame;
}

static int ensureNetCacheCapacity(void)
{
    net_req_t *newCache;
    int newCapacity;

    if (gNetCacheCount < gNetCacheCapacity)
        return 1;

    newCapacity = gNetCacheCapacity ? gNetCacheCapacity * 2 : NET_CACHE_INITIAL_CAPACITY;
    newCache = (net_req_t *)realloc(gNetCache, sizeof(net_req_t) * newCapacity);
    if (!newCache)
        return 0;

    gNetCache = newCache;
    memset(&gNetCache[gNetCacheCapacity], 0, sizeof(net_req_t) * (newCapacity - gNetCacheCapacity));
    gNetCacheCapacity = newCapacity;
    return 1;
}

static int ps5CacheTextMatches(const char *cached, const char *value)
{
    return value == NULL || value[0] == '\0' || cached[0] == '\0' || strcmp(cached, value) == 0;
}

static net_req_t *findNetCacheEntryForGame(const char *title, const char *startup, const char *devicePrefix)
{
    int i;

    if (!title)
        return NULL;

    for (i = 0; i < gNetCacheCount; i++) {
        if (strcmp(gNetCache[i].gameTitle, title) == 0 &&
            ps5CacheTextMatches(gNetCache[i].startup, startup) &&
            ps5CacheTextMatches(gNetCache[i].devicePrefix, devicePrefix))
            return &gNetCache[i];
    }

    return NULL;
}

static net_req_t *findNetCacheEntry(const char *title)
{
    return findNetCacheEntryForGame(title, NULL, NULL);
}

static void sweepPS5TextureCache(void)
{
    int i;

    for (i = 0; i < gNetCacheCount; i++) {
        if (gNetCache[i].hasTex == 1 &&
            gNetCache[i].lastCoverFrame + PS5_TEXTURE_KEEP_FRAMES < gPS5TextureFrame) {
            unloadPS5CoverTexture(&gNetCache[i]);
        }
        if (gNetCache[i].hasLogoTex == 1 &&
            gNetCache[i].lastLogoFrame + PS5_TEXTURE_KEEP_FRAMES < gPS5TextureFrame) {
            unloadPS5LogoTexture(&gNetCache[i]);
        }
    }
}

static void getCleanGameName(const char *src, char *dst, int max_len) {
    int i = 0, j = 0;
    while (src[i] != '\0' && j < max_len - 1) {
        char c = src[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            dst[j++] = c;
        } else if (c == ' ') {
            dst[j++] = '_';
        }
        i++;
    }
    dst[j] = '\0';
}

static void joinPath(char *dst, size_t maxLen, const char *dir, const char *file) {
    char sep = '/';
    if (strncasecmp(dir, "host", 4) == 0) {
        sep = '\\';
    }
    snprintf(dst, maxLen, "%s%c%s", dir, sep, file);
}

static void getGameColors(const char *title, u8 *cardR, u8 *cardG, u8 *cardB, u8 *bgR, u8 *bgG, u8 *bgB);

static const char *stopwords[] = {
    "the", "and", "for", "with", "you", "are", "this", "that", "from", "der", "die", "das", "und", "ein", "eine", "of", "in", "on", "at", "by", "an", "to", "is", "a", "or", "as"
};

static int isStopword(const char *word) {
    int i;
    for (i = 0; i < sizeof(stopwords) / sizeof(stopwords[0]); i++) {
        if (strcmp(word, stopwords[i]) == 0) return 1;
    }
    return 0;
}

static int getTitleKeywords(const char *title, char keywords[16][32]) {
    int count = 0;
    char temp[128];
    int i;
    for (i = 0; title[i] && i < 127; i++) {
        char c = title[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            temp[i] = (c >= 'A' && c <= 'Z') ? (c - 'A' + 'a') : c;
        } else {
            temp[i] = ' ';
        }
    }
    temp[i] = '\0';

    char *tok = strtok(temp, " ");
    while (tok && count < 16) {
        if (strlen(tok) >= 2 && !isStopword(tok)) {
            strncpy(keywords[count], tok, 31);
            keywords[count][31] = '\0';
            count++;
        }
        tok = strtok(NULL, " ");
    }
    return count;
}

static int countKeywordMatches(const char *fileNameLower, char keywords[16][32], int keywordCount) {
    int matches = 0;
    int i;
    for (i = 0; i < keywordCount; i++) {
        if (strstr(fileNameLower, keywords[i]) != NULL) {
            matches++;
        }
    }
    return matches;
}

static int hasKeywordRun(const char *fileNameLower, char keywords[16][32], int keywordCount, int runLength)
{
    int i;
    char pattern[128];

    if (keywordCount < runLength)
        return 0;

    for (i = 0; i <= keywordCount - runLength; i++) {
        int j;
        pattern[0] = '\0';
        for (j = 0; j < runLength; j++) {
            if (j > 0)
                strncat(pattern, "_", sizeof(pattern) - strlen(pattern) - 1);
            strncat(pattern, keywords[i + j], sizeof(pattern) - strlen(pattern) - 1);
        }
        if (strstr(fileNameLower, pattern) != NULL)
            return 1;
    }

    return 0;
}

static void normalizeAlphaNumLower(const char *src, char *dst, int maxLen)
{
    int i, j = 0;
    for (i = 0; src[i] && j < maxLen - 1; i++) {
        char c = src[i];
        if (c >= 'A' && c <= 'Z')
            c = c - 'A' + 'a';
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            dst[j++] = c;
    }
    dst[j] = '\0';
}

static int scoreCoverName(const char *coverName, char keywords[16][32], int keywordCount, const char *exactTitle)
{
    char coverAlpha[128];
    int matches;

    normalizeAlphaNumLower(coverName, coverAlpha, sizeof(coverAlpha));
    if (!strcmp(coverAlpha, exactTitle))
        return 1000;

    matches = countKeywordMatches(coverName, keywords, keywordCount);
    if (hasKeywordRun(coverName, keywords, keywordCount, 3) || matches >= 3)
        return 300 + matches;
    if (hasKeywordRun(coverName, keywords, keywordCount, 2) || matches >= 2)
        return 200 + matches;

    return 0;
}

static void findBuiltInCoverForGame(const char *gameTitle, char *matchedPath, int maxLen)
{
    char keywords[16][32];
    char exactTitle[128];
    int keywordCount = getTitleKeywords(gameTitle, keywords);
    int i;
    int bestScore = 0;
    int bestIdx = -1;

    normalizeAlphaNumLower(gameTitle, exactTitle, sizeof(exactTitle));

    for (i = 0; i < gPS5CoverAssetCount; i++) {
        int score = scoreCoverName(gPS5CoverAssets[i].name, keywords, keywordCount, exactTitle);
        if (score > bestScore) {
            bestScore = score;
            bestIdx = i;
        }
    }

    if (bestIdx >= 0)
        snprintf(matchedPath, maxLen, "embedded:%s", gPS5CoverAssets[bestIdx].name);
    else
        matchedPath[0] = '\0';
}

extern volatile unsigned int gBdmEventGeneration;

int debugOpenProbe(const char *path)
{
    extern int gNetworkStartup;

    if (path != NULL) {
        if (bdmIsUsbPathDisconnected(path))
            return -1;
        if (strncmp(path, "smb", 3) == 0 && gNetworkStartup != 0)
            return -1;
    }

    return open(path, O_RDONLY);
}

static int ps5StartupLooksResolved(const char *startup)
{
    int i;
    if (startup == NULL || strlen(startup) != GAME_STARTUP_MAX - 1)
        return 0;
    if (startup[4] != '_' || startup[8] != '.')
        return 0;
    for (i = 0; i < 4; i++) {
        if (!((startup[i] >= 'A' && startup[i] <= 'Z') || (startup[i] >= 'a' && startup[i] <= 'z')))
            return 0;
    }
    for (i = 5; i < 8; i++) {
        if (startup[i] < '0' || startup[i] > '9')
            return 0;
    }
    for (i = 9; i < 11; i++) {
        if (startup[i] < '0' || startup[i] > '9')
            return 0;
    }
    return 1;
}

static void triggerNetFetch(const char *title, const char *startup, const char *devicePrefix, int allowDeviceProbe) {
    extern int gPS5ShowGamesLogo;
    char matchedPath[256];
    u8 cardR = 100, cardG = 100, cardB = 100;
    u8 bgR = 24, bgG = 24, bgB = 24;
    net_req_t *existing = findNetCacheEntryForGame(title, startup, devicePrefix);

    if (existing != NULL && existing->hasTex != 0 &&
        (!gPS5ShowGamesLogo || existing->logoPath[0] != '\0' || existing->hasLogoTex == -1))
        return;

    if (!ensureNetCacheCapacity())
        return;

    int idx;
    if (existing != NULL) {
        idx = existing - gNetCache;
        unloadPS5CoverTexture(existing);
        unloadPS5LogoTexture(existing);
        existing->coverPath[0] = '\0';
        existing->logoPath[0] = '\0';
        existing->hasTex = 0;
        existing->hasLogoTex = 0;
    } else {
        idx = gNetCacheCount++;
        memset(&gNetCache[idx], 0, sizeof(gNetCache[idx]));
    }
    strncpy(gNetCache[idx].gameTitle, title, 63);
    gNetCache[idx].gameTitle[63] = '\0';
    getCleanGameName(title, gNetCache[idx].cleanName, 64); if (startup) { strncpy(gNetCache[idx].startup, startup, sizeof(gNetCache[idx].startup) - 1); gNetCache[idx].startup[sizeof(gNetCache[idx].startup) - 1] = '\0'; } else { gNetCache[idx].startup[0] = '\0'; }
    if (devicePrefix) {
        strncpy(gNetCache[idx].devicePrefix, devicePrefix, sizeof(gNetCache[idx].devicePrefix) - 1);
        gNetCache[idx].devicePrefix[sizeof(gNetCache[idx].devicePrefix) - 1] = '\0';
    } else {
        gNetCache[idx].devicePrefix[0] = '\0';
    }
    gNetCache[idx].state = 1;
    gNetCache[idx].hasColor = 0;

    matchedPath[0] = '\0';
    if (allowDeviceProbe && ps5StartupLooksResolved(startup)) {
        ps5BuildDeviceAssetPath(matchedPath, sizeof(matchedPath), devicePrefix, "ART", startup, "COV");
    }
    if (matchedPath[0] == '\0' && (!allowDeviceProbe || ps5StartupLooksResolved(startup))) {
        findBuiltInCoverForGame(title, matchedPath, sizeof(matchedPath));
    }

    char logoPath[256] = {0};
    if (allowDeviceProbe && ps5StartupLooksResolved(startup)) {
        ps5BuildDeviceAssetPath(logoPath, sizeof(logoPath), devicePrefix, "LOGO", startup, "LOGO");
    }
    strncpy(gNetCache[idx].logoPath, logoPath, sizeof(gNetCache[idx].logoPath) - 1);
    gNetCache[idx].logoPath[sizeof(gNetCache[idx].logoPath) - 1] = '\0';
    if (gNetCache[idx].logoPath[0] == '\0') {
        gNetCache[idx].hasLogoTex = -1;
    } else {
        gNetCache[idx].hasLogoTex = 0;
    }

    getGameColors(title, &cardR, &cardG, &cardB, &bgR, &bgG, &bgB);
    gNetCache[idx].state = 2;
    gNetCache[idx].cardR = cardR;
    gNetCache[idx].cardG = cardG;
    gNetCache[idx].cardB = cardB;
    gNetCache[idx].bgR = bgR;
    gNetCache[idx].bgG = bgG;
    gNetCache[idx].bgB = bgB;
    gNetCache[idx].hasColor = 1;
    if (matchedPath[0] != '\0') {
        strncpy(gNetCache[idx].coverPath, matchedPath, sizeof(gNetCache[idx].coverPath) - 1);
        gNetCache[idx].coverPath[sizeof(gNetCache[idx].coverPath) - 1] = '\0';
        gNetCache[idx].hasTex = 0;
    } else {
        gNetCache[idx].coverPath[0] = '\0';
        gNetCache[idx].hasTex = -1;
    }
}

static void ps5ResolveArtworkStartupTask(void)
{
    item_list_t *list = gPS5ArtworkResolveList;
    int sourceId = gPS5ArtworkResolveSourceId;
    int cacheIdx = gPS5ArtworkResolveCacheIndex;
    unsigned int gen = gPS5ArtworkResolveGeneration;
    base_game_info_t *game;
    char *prefix;

    if (!gPS5LaunchingGame && list != NULL && sourceId >= 0 && list->mode == ETH_MODE && list->itemGet != NULL) {
        game = (base_game_info_t *)list->itemGet(list, sourceId);
        prefix = list->itemGetPrefix != NULL ? list->itemGetPrefix(list) : NULL;
        if (game != NULL && game->format == GAME_FORMAT_ISO && prefix != NULL && prefix[0] != '\0') {
            if (sbResolveISOStartup(game, prefix, "\\") == 0)
                gPS5ArtworkResolveDirty = 1;
        }
    }

    if (gen == gPS5CacheGeneration && cacheIdx >= 0 && cacheIdx < gNetCacheCount)
        gNetCache[cacheIdx].resolveTried = 1;

    gPS5ArtworkResolveList = NULL;
    gPS5ArtworkResolveSourceId = -1;
    gPS5ArtworkResolveCacheIndex = -1;
    gPS5ArtworkResolveRunning = 0;
}

static void ps5QueueArtworkStartupResolve(item_list_t *list, int sourceId, const char *startup, net_req_t *cacheEntry)
{
    int cacheIdx = -1;

    if (gPS5LaunchingGame || gPS5ArtworkResolveRunning || gPS5CarouselNavInterrupt > 0)
        return;

    if (list == NULL || sourceId < 0 || list->mode != ETH_MODE || ps5StartupLooksResolved(startup))
        return;

    if (cacheEntry != NULL) {
        if (cacheEntry->resolveTried)
            return;
        cacheIdx = (int)(cacheEntry - gNetCache);
        if (cacheIdx < 0 || cacheIdx >= gNetCacheCount)
            cacheIdx = -1;
    }

    gPS5ArtworkResolveList = list;
    gPS5ArtworkResolveSourceId = sourceId;
    gPS5ArtworkResolveCacheIndex = cacheIdx;
    gPS5ArtworkResolveGeneration = gPS5CacheGeneration;
    gPS5ArtworkResolveRunning = 1;
    if (ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5ResolveArtworkStartupTask) < 0)
        gPS5ArtworkResolveRunning = 0;
}

void ps5PauseAndDrainAsyncTasks(void)
{
    extern int gPS5ScreensaverActive;
    int waited = 0;

    gPS5LaunchingGame = 1;
    gPS5ScreensaverActive = 0;

    // Wait cleanly for detached cover loader thread and IO startup resolver before launching or deinit()
    while ((gPS5AsyncTexRunning || gPS5ArtworkResolveRunning) && waited < 400) {
        DelayThread(10000);
        waited++;
    }

    if (gPS5AsyncTexDone)
        ps5CompleteAsyncTextureLoad();
}

void ps5ResumeAsyncTasks(void)
{
    gPS5LaunchingGame = 0;
}

static net_req_t *preparePS5CarouselCardMedia(struct menu_list *menu, submenu_list_t *currItem, const char *title, int isUnplugged, int allowDeviceProbe)
{
    extern int gPS5ShowCoverImages;
    extern int gPS5ShowGamesLogo;
    net_req_t *cacheEntry;
    char *prefix = "";
    const char *startup = NULL;
    int allowCardDeviceProbe = allowDeviceProbe;
    int sourceId;
    item_list_t *list = NULL;

    if (title == NULL || currItem == NULL || menu == NULL || menu->item == NULL || !(gPS5ShowCoverImages || gPS5ShowGamesLogo))
        return NULL;

    list = resolveThemeGameItem(menu->item->userdata, currItem->item.id, &sourceId);
    if (list != NULL) {
        int isBdmMode = list->mode >= BDM_MODE && list->mode < ETH_MODE;
        if (list->itemGetPrefix)
            prefix = list->itemGetPrefix(list);
        if (isBdmMode && (prefix == NULL || prefix[0] == '\0' || bdmIsUsbPathDisconnected(prefix)))
            allowCardDeviceProbe = 0;
        if (list->itemGetStartup)
            startup = list->itemGetStartup(list, sourceId);
    }

    cacheEntry = findNetCacheEntryForGame(title, startup, prefix);
    if (cacheEntry != NULL) {
        // Resolve unresolved SMB ISO startup IDs at most once per entry (avoid endless mount retries)
        if (!ps5StartupLooksResolved(startup) && !cacheEntry->resolveTried)
            ps5QueueArtworkStartupResolve(list, sourceId, startup, cacheEntry);

        // If SMB startup ID was just resolved, upgrade cache entry without clearing all other covers!
        if (allowCardDeviceProbe && ps5StartupLooksResolved(startup) && !ps5StartupLooksResolved(cacheEntry->startup)) {
            triggerNetFetch(title, startup, prefix, allowCardDeviceProbe);
            cacheEntry = findNetCacheEntryForGame(title, startup, prefix);
            if (cacheEntry == NULL)
                return NULL;
        }
        if (cacheEntry->state == 2 && cacheEntry->coverPath[0] != '\0') {
            cacheEntry->lastCoverFrame = gPS5TextureFrame;
            if (cacheEntry->hasTex == 0 && !isUnplugged && gPS5CarouselNavInterrupt <= 0 && gPS5TextureLoadsThisFrame < PS5_MAX_TEXTURE_LOADS_PER_FRAME) {
                if (ps5QueueTextureLoad(cacheEntry, 0))
                    gPS5TextureLoadsThisFrame++;
            }
        }
        return cacheEntry;
    }

    if (!isUnplugged && gPS5CarouselNavInterrupt <= 0 && gPS5TextureLoadsThisFrame < PS5_MAX_TEXTURE_LOADS_PER_FRAME) {
        triggerNetFetch(title, startup, prefix, allowCardDeviceProbe);
        cacheEntry = findNetCacheEntryForGame(title, startup, prefix);
        if (cacheEntry != NULL && !ps5StartupLooksResolved(startup) && !cacheEntry->resolveTried)
            ps5QueueArtworkStartupResolve(list, sourceId, startup, cacheEntry);
        if (cacheEntry != NULL && cacheEntry->hasTex == 0 && cacheEntry->coverPath[0] != '\0') {
            if (ps5QueueTextureLoad(cacheEntry, 0))
                gPS5TextureLoadsThisFrame++;
        }
    }

    return cacheEntry;
}

static void getGameColors(const char *title, u8 *cardR, u8 *cardG, u8 *cardB, u8 *bgR, u8 *bgG, u8 *bgB)
{
    int cacheIdx;
    for (cacheIdx = 0; cacheIdx < gNetCacheCount; cacheIdx++) {
        if (strcmp(gNetCache[cacheIdx].gameTitle, title) == 0) {
            if (gNetCache[cacheIdx].hasColor) {
                *cardR = gNetCache[cacheIdx].cardR;
                *cardG = gNetCache[cacheIdx].cardG;
                *cardB = gNetCache[cacheIdx].cardB;
                *bgR = gNetCache[cacheIdx].bgR;
                *bgG = gNetCache[cacheIdx].bgG;
                *bgB = gNetCache[cacheIdx].bgB;
                return;
            }
            break;
        }
    }
    if (strstr(title, "God of War")) {
        *cardR = 232; *cardG = 68;  *cardB = 92;  // Vivid Coral Crimson
        *bgR = 160;  *bgG = 90;  *bgB = 120;
    } else if (strstr(title, "Grand Theft Auto") || strstr(title, "GTA")) {
        *cardR = 248; *cardG = 148; *cardB = 42;  // Sunset Tangerine
        *bgR = 180;  *bgG = 130; *bgB = 72;
    } else if (strstr(title, "Gran Turismo")) {
        *cardR = 28;  *cardG = 146; *cardB = 242; // PlayStation Aero Azure
        *bgR = 54;   *bgG = 148; *bgB = 228;
    } else if (strstr(title, "Metal Gear")) {
        *cardR = 46;  *cardG = 188; *cardB = 122; // Spring Emerald Mint
        *bgR = 64;   *bgG = 186; *bgB = 140;
    } else if (strstr(title, "Devil May Cry")) {
        *cardR = 136; *cardG = 96;  *cardB = 238; // Electric Periwinkle
        *bgR = 126;  *bgG = 110; *bgB = 216;
    } else if (strstr(title, "Final Fantasy")) {
        *cardR = 26;  *cardG = 196; *cardB = 214; // Crystal Lagoon Cyan
        *bgR = 46;   *bgG = 192; *bgB = 210;
    } else if (strstr(title, "Shadow of the Colossus")) {
        *cardR = 96;  *cardG = 168; *cardB = 204; // Sky Slate Aqua
        *bgR = 96;   *bgG = 160; *bgB = 196;
    } else if (strstr(title, "Resident Evil")) {
        *cardR = 216; *cardG = 74;  *cardB = 126; // Berry Magenta
        *bgR = 168;  *bgG = 96;  *bgB = 142;
    } else if (strstr(title, "Tekken")) {
        *cardR = 242; *cardG = 182; *cardB = 44;  // Sunny Gold
        *bgR = 178;  *bgG = 162; *bgB = 82;
    } else if (strstr(title, "Silent Hill")) {
        *cardR = 72;  *cardG = 176; *cardB = 168; // Misty Seafoam
        *bgR = 84;   *bgG = 172; *bgB = 170;
    } else {
        // Cheerful Frutiger Aero jewel palette derived deterministically from title
        static const u8 aeroPalette[8][3] = {
            { 28,  166, 244 }, // Sky Azure
            { 28,  204, 196 }, // Tropical Aqua
            { 74,  212, 132 }, // Spring Mint
            { 98,  136, 246 }, // Periwinkle Blue
            { 244, 132, 168 }, // Bubblegum Coral
            { 248, 168, 56  }, // Citrus Sun
            { 148, 114, 244 }, // Dreamy Lavender
            { 36,  188, 224 }  // PlayStation Cyan
        };
        unsigned int hash = 5381;
        const char *p;
        for (p = title; *p; p++) {
            hash = ((hash << 5) + hash) + (unsigned char)*p;
        }
        int idx = hash % 8;
        *cardR = aeroPalette[idx][0];
        *cardG = aeroPalette[idx][1];
        *cardB = aeroPalette[idx][2];
        *bgR = aeroPalette[idx][0];
        *bgG = aeroPalette[idx][1];
        *bgB = aeroPalette[idx][2];
    }
}

typedef struct {
    const char *serial;     // Cleaned lowercase alphanumeric serial
    const char *cleanTitle; // Cleaned lowercase alphanumeric title
    const char *company;
} popular_game_t;

static const popular_game_t gPopularGames[] = {
    // GTA Series
    {"slus20946", "grandtheftautosanandreas", "Rockstar Games"},
    {"sles52541", "grandtheftautosanandreas", "Rockstar Games"},
    {"slpm66119", "grandtheftautosanandreas", "Rockstar Games"},
    {"slus20552", "grandtheftautovicecity", "Rockstar Games"},
    {"sles51061", "grandtheftautovicecity", "Rockstar Games"},
    {"slus20062", "grandtheftauto3", "Rockstar Games"},
    {"sles50330", "grandtheftauto3", "Rockstar Games"},
    {"slus20062", "grandtheftautoiii", "Rockstar Games"},
    {"sles50330", "grandtheftautoiii", "Rockstar Games"},

    // Gran Turismo
    {"scus97102", "granturismo3aspec", "Polyphony Digital"},
    {"sces50294", "granturismo3aspec", "Polyphony Digital"},
    {"scus97102", "granturismo3", "Polyphony Digital"},
    {"sces50294", "granturismo3", "Polyphony Digital"},
    {"scus97328", "granturismo4", "Polyphony Digital"},
    {"sces51719", "granturismo4", "Polyphony Digital"},

    // God of War
    {"scus97111", "godofwar", "Santa Monica Studio"},
    {"sces53081", "godofwar", "Santa Monica Studio"},
    {"scus97481", "godofwar2", "Santa Monica Studio"},
    {"sces54206", "godofwar2", "Santa Monica Studio"},
    {"scus97481", "godofwarii", "Santa Monica Studio"},
    {"sces54206", "godofwarii", "Santa Monica Studio"},

    // Metal Gear Solid
    {"slus20915", "metalgearsolid3snakeeter", "Konami"},
    {"sles52584", "metalgearsolid3snakeeter", "Konami"},
    {"slus20915", "metalgearsolid3", "Konami"},
    {"sles52584", "metalgearsolid3", "Konami"},
    {"slus20144", "metalgearsolid2sonsofliberty", "Konami"},
    {"sles50383", "metalgearsolid2sonsofliberty", "Konami"},
    {"slus20144", "metalgearsolid2", "Konami"},
    {"sles50383", "metalgearsolid2", "Konami"},

    // Final Fantasy
    {"slus20312", "finalfantasy10", "Square Enix"},
    {"sles50490", "finalfantasy10", "Square Enix"},
    {"slus20312", "finalfantasyx", "Square Enix"},
    {"sles50490", "finalfantasyx", "Square Enix"},
    {"slus20963", "finalfantasy12", "Square Enix"},
    {"sles54354", "finalfantasy12", "Square Enix"},
    {"slus20963", "finalfantasyxii", "Square Enix"},
    {"sles54354", "finalfantasyxii", "Square Enix"},

    // Resident Evil & Silent Hill
    {"slus21134", "residentevil4", "Capcom"},
    {"sles53702", "residentevil4", "Capcom"},
    {"slus20228", "silenthill2", "Konami"},
    {"sles50382", "silenthill2", "Konami"},
    {"sles51156", "silenthill2", "Konami"},
    {"slus20633", "silenthill3", "Konami"},
    {"sles51434", "silenthill3", "Konami"},
    {"slus20873", "silenthill4", "Konami"},
    {"sles52445", "silenthill4", "Konami"},
    {"slus20184", "residentevilcodeveronica", "Capcom"},
    {"sles50306", "residentevilcodeveronica", "Capcom"},
    {"slus20765", "residenteviloutbreak", "Capcom"},
    {"sles51586", "residenteviloutbreak", "Capcom"},

    // Kingdom Hearts
    {"slus20374", "kingdomhearts", "Square Enix"},
    {"sles51228", "kingdomhearts", "Square Enix"},
    {"slus21005", "kingdomhearts2", "Square Enix"},
    {"sles54114", "kingdomhearts2", "Square Enix"},
    {"slus21005", "kingdomheartsii", "Square Enix"},
    {"sles54114", "kingdomheartsii", "Square Enix"},

    // Others
    {"slus21207", "dragonquestviii", "Level-5"},
    {"sles53974", "dragonquestviii", "Level-5"},
    {"slus21207", "dragonquest8", "Level-5"},
    {"sles53974", "dragonquest8", "Level-5"},
    {"slus21361", "okami", "Capcom"},
    {"sles54439", "okami", "Capcom"},
    {"slus20022", "devilmaycry", "Capcom"},
    {"sles50386", "devilmaycry", "Capcom"},
    {"slus21132", "devilmaycry3", "Capcom"},
    {"sles53038", "devilmaycry3", "Capcom"},
    {"scus97472", "shadowofthecolossus", "Team Ico"},
    {"sces53326", "shadowofthecolossus", "Team Ico"},

    {"scus97124", "jakanddaxter", "Naughty Dog"},
    {"sces50361", "jakanddaxter", "Naughty Dog"},
    {"scus97265", "jak2", "Naughty Dog"},
    {"sces51608", "jak2", "Naughty Dog"},
    {"scus97330", "jak3", "Naughty Dog"},
    {"sces52460", "jak3", "Naughty Dog"},

    {"scus97199", "ratchetclank", "Insomniac Games"},
    {"sces50916", "ratchetclank", "Insomniac Games"},
    {"scus97155", "slycooper", "Sucker Punch"},
    {"sces51190", "slycooper", "Sucker Punch"},
    {"scus97316", "sly2", "Sucker Punch"},
    {"sces52529", "sly2", "Sucker Punch"},
    {"scus97464", "sly3", "Sucker Punch"},
    {"sces53845", "sly3", "Sucker Punch"},

    {"slus21050", "burnout3", "Criterion Games"},
    {"sles52585", "burnout3", "Criterion Games"},
    {"slus21242", "burnoutrevenge", "Criterion Games"},
    {"sles53506", "burnoutrevenge", "Criterion Games"},

    {"slus20811", "needforspeedunderground", "EA Games"},
    {"sles51967", "needforspeedunderground", "EA Games"},
    {"slus21065", "needforspeedunderground2", "EA Games"},
    {"sles52725", "needforspeedunderground2", "EA Games"},
    {"slus21244", "needforspeedmostwanted", "EA Games"},
    {"sles53507", "needforspeedmostwanted", "EA Games"},

    {"slus21269", "bully", "Rockstar Games"},
    {"sles54227", "bully", "Rockstar Games"},
    {"slus20743", "princeofpersia", "Ubisoft"},
    {"sles51918", "princeofpersia", "Ubisoft"},

    {"slus21022", "tekken5", "Namco"},
    {"sles53201", "tekken5", "Namco"},
    {"slus20015", "tekkentag", "Namco"},
    {"sles50001", "tekkentag", "Namco"},
    {"slus20643", "soulcalibur2", "Namco"},
    {"sles51702", "soulcalibur2", "Namco"},
    {"slus21223", "soulcalibur3", "Namco"},
    {"sles53312", "soulcalibur3", "Namco"},

    {"slus21004", "defjamfightforny", "EA Games"},
    {"sles52545", "defjamfightforny", "EA Games"},
    {"slus20565", "defjamvendetta", "EA Games"},
    {"sles51459", "defjamvendetta", "EA Games"},

    {"slus20322", "midnightclub2", "Rockstar Games"},
    {"sles51356", "midnightclub2", "Rockstar Games"},
    {"slus21029", "midnightclub3", "Rockstar Games"},
    {"sles53036", "midnightclub3", "Rockstar Games"},

    {"slus20041", "tonyhawksproskater3", "Activision"},
    {"sles50438", "tonyhawksproskater3", "Activision"},
    {"slus20504", "tonyhawksproskater4", "Activision"},
    {"sles51196", "tonyhawksproskater4", "Activision"},
    {"slus20729", "tonyhawksunderground", "Activision"},
    {"sles51882", "tonyhawksunderground", "Activision"},
    {"slus21020", "tonyhawksunderground2", "Activision"},
    {"sles52647", "tonyhawksunderground2", "Activision"},

    {"slus21376", "black", "Criterion Games"},
    {"sles53886", "black", "Criterion Games"},

    {"slus20881", "mortalkombatdeception", "Midway Games"},
    {"sles52724", "mortalkombatdeception", "Midway Games"},
    {"slus20423", "mortalkombatdeadlyalliance", "Midway Games"},
    {"sles51244", "mortalkombatdeadlyalliance", "Midway Games"},
    {"slus21087", "mortalkombatshaolinmonks", "Midway Games"},
    {"sles53524", "mortalkombatshaolinmonks", "Midway Games"},
    {"slus21410", "mortalkombatarmageddon", "Midway Games"},
    {"sles54316", "mortalkombatarmageddon", "Midway Games"},

    {"slus20724", "spiderman2", "Activision"},
    {"sles52372", "spiderman2", "Activision"},
    {"slus21240", "starwarsbattlefront2", "LucasArts"},
    {"sles53531", "starwarsbattlefront2", "LucasArts"},
    {"slus21240", "starwarsbattlefrontii", "LucasArts"},
    {"sles53531", "starwarsbattlefrontii", "LucasArts"},
    {"slus20898", "starwarsbattlefront", "LucasArts"},
    {"sles52450", "starwarsbattlefront", "LucasArts"},

    {"slus21106", "splintercellchaostheory", "Ubisoft"},
    {"sles53106", "splintercellchaostheory", "Ubisoft"},
    {"slus20321", "splintercell", "Ubisoft"},
    {"sles51256", "splintercell", "Ubisoft"},

    {"slus21153", "hitmanbloodmoney", "IO Interactive"},
    {"sles53656", "hitmanbloodmoney", "IO Interactive"},
    {"slus20144", "hitman2", "IO Interactive"},
    {"sles50703", "hitman2", "IO Interactive"},
    {"slus20882", "hitmancontracts", "IO Interactive"},
    {"sles52014", "hitmancontracts", "IO Interactive"},

    {"slus20216", "maxpayne", "Rockstar Games"},
    {"sles50277", "maxpayne", "Rockstar Games"},
    {"slus20728", "maxpayne2", "Rockstar Games"},
    {"sles52091", "maxpayne2", "Rockstar Games"},

    {"slus20018", "onimushawarlords", "Capcom"},
    {"sles50181", "onimushawarlords", "Capcom"},
    {"slus20393", "onimusha2", "Capcom"},
    {"sles50930", "onimusha2", "Capcom"},
    {"slus20694", "onimusha3", "Capcom"},
    {"sles52157", "onimusha3", "Capcom"},

    {"slus20204", "beyondgoodevil", "Ubisoft"},
    {"sles51916", "beyondgoodevil", "Ubisoft"},
    {"slus21008", "katamaridamacy", "Namco"},
    {"slus21237", "welovekatamari", "Namco"},
    {"sles54035", "welovekatamari", "Namco"},

    {"slus20326", "ssxtricky", "EA Sports"},
    {"sles50577", "ssxtricky", "EA Sports"},
    {"slus20772", "ssx3", "EA Sports"},
    {"sles51648", "ssx3", "EA Sports"},
    {"slus20650", "nbastreetvol2", "EA Sports"},
    {"sles51568", "nbastreetvol2", "EA Sports"},
    {"slus20968", "nbastreetv3", "EA Sports"},
    {"sles52956", "nbastreetv3", "EA Sports"},

    {"slus20979", "destroyallhumans", "THQ"},
    {"sles53160", "destroyallhumans", "THQ"},
    {"slus21437", "destroyallhumans2", "THQ"},
    {"sles54245", "destroyallhumans2", "THQ"},

    {"slus20624", "simpsonshitrun", "Vivendi Games"},
    {"sles51823", "simpsonshitrun", "Vivendi Games"},
    {"slus20199", "simpsonsroadrage", "Vivendi Games"},
    {"sles50460", "simpsonsroadrage", "Vivendi Games"},

    {"slus20238", "crashbandicoot", "Traveller's Tales"},
    {"sles50386", "crashbandicoot", "Traveller's Tales"},
    {"slus20909", "crashtwinsanity", "Traveller's Tales"},
    {"sles52568", "crashtwinsanity", "Traveller's Tales"},
    {"slus20453", "spyro", "Universal Interactive"},
    {"sles51153", "spyro", "Universal Interactive"},

    {"slus21224", "guitarhero", "RedOctane"},
    {"slus21443", "guitarhero2", "RedOctane"},
    {"sles54435", "guitarhero2", "RedOctane"},
    {"slus21671", "guitarhero3", "Activision"},
    {"sles54944", "guitarhero3", "Activision"},

    {"slus21569", "persona3", "Atlus"},
    {"sles55018", "persona3", "Atlus"},
    {"slus21782", "persona4", "Atlus"},
    {"sles55473", "persona4", "Atlus"},

    {"slus20685", "apeescape2", "Sony Computer Ent."},
    {"sces50964", "apeescape2", "Sony Computer Ent."},
    {"slus21177", "apeescape3", "Sony Computer Ent."},
    {"sces53642", "apeescape3", "Sony Computer Ent."},

    {"slus20827", "manhunt", "Rockstar Games"},
    {"sles52023", "manhunt", "Rockstar Games"},
    {"slus21613", "manhunt2", "Rockstar Games"},
    {"sles54819", "manhunt2", "Rockstar Games"},

    {"slus20565", "championsofnorrath", "Sony Online Ent."},
    {"sles52325", "championsofnorrath", "Sony Online Ent."},
    {"scus97111", "darkcloud", "Level-5"},
    {"sces50252", "darkcloud", "Level-5"},
    {"scus97213", "darkcloud2", "Level-5"},
    {"sces51624", "darkcloud2", "Level-5"},
    {"slus20469", "xenosaga", "Monolith Soft"},
    {"slus20666", "disgaeahourofdarkness", "Nippon Ichi"},
    {"sles52329", "disgaeahourofdarkness", "Nippon Ichi"},
    {"slus21218", "urbanreign", "Bandai Namco"},
    {"sles53553", "urbanreign", "Bandai Namco"}
};

static const char *getGameDeveloper(const char *startup, const char *title)
{
    int i;
    int numPopularGames = sizeof(gPopularGames) / sizeof(gPopularGames[0]);

    if (startup && startup[0] != '\0') {
        char cleanStartup[64];
        int sLen = 0;
        for (i = 0; startup[i] != '\0' && sLen < 63; i++) {
            char c = startup[i];
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
                cleanStartup[sLen++] = c;
            } else if (c >= 'A' && c <= 'Z') {
                cleanStartup[sLen++] = c + 32;
            }
        }
        cleanStartup[sLen] = '\0';

        // 1. Direct Game ID (Serial) matching (highest priority!)
        for (i = 0; i < numPopularGames; i++) {
            if (gPopularGames[i].serial && gPopularGames[i].serial[0] != '\0') {
                if (strcmp(cleanStartup, gPopularGames[i].serial) == 0) {
                    return gPopularGames[i].company;
                }
            }
        }
    }

    // 2. Title matching (fallback)
    static char cleanTitle[128];
    getCleanGameName(title, cleanTitle, sizeof(cleanTitle));

    // Convert cleanTitle to lowercase alphanumeric (remove underscores, etc.)
    char cleanTitleAlpha[128];
    int tLen = 0;
    for (i = 0; cleanTitle[i] != '\0' && tLen < 127; i++) {
        char c = cleanTitle[i];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            cleanTitleAlpha[tLen++] = c;
        } else if (c >= 'A' && c <= 'Z') {
            cleanTitleAlpha[tLen++] = c + 32;
        }
    }
    cleanTitleAlpha[tLen] = '\0';

    for (i = 0; i < numPopularGames; i++) {
        if (gPopularGames[i].cleanTitle && gPopularGames[i].cleanTitle[0] != '\0') {
            if (strstr(cleanTitleAlpha, gPopularGames[i].cleanTitle) != NULL ||
                strstr(gPopularGames[i].cleanTitle, cleanTitleAlpha) != NULL) {
                return gPopularGames[i].company;
            }
        }
    }

    return "PlayStation 2";
}

void drawPS5GameHeaderArtwork(const char *title, int x, int y, int w, int h)
{
    net_req_t *entry = findNetCacheEntry(title);
    u8 cardR, cardG, cardB, bgR, bgG, bgB;
    int drawW = ps5CarouselBoxWidthForHeight(h);

    if (entry && entry->coverPath[0] != '\0') {
        entry->lastCoverFrame = gPS5TextureFrame;
        if (entry->hasTex == 0 && gPS5TextureLoadsThisFrame < PS5_MAX_TEXTURE_LOADS_PER_FRAME) {
            if (ps5QueueTextureLoad(entry, 0))
                gPS5TextureLoadsThisFrame++;
        }

        if (entry->hasTex == 1) {
            thmDrawAeroGlassPanelWide(x - 3, y - 3, drawW + 6, h + 6, 8,
                                      GS_SETREG_RGBA(0xEE, 0xFA, 0xFF, 0x7A),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x1A);
            rmDrawRoundedBoxCoverWide(&entry->coverTex, x, y, drawW, h, 5, 1);
            return;
        }
    }

    getGameColors(title, &cardR, &cardG, &cardB, &bgR, &bgG, &bgB);
    thmDrawAeroGlassPanelWide(x, y, drawW, h, 6, GS_SETREG_RGBA(cardR, cardG, cardB, 0x74), GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x76), 0x42);
}

int thmDrawAeroIconAndText(int iconId, const char *text, int font, int x, int y, u64 textColor, int iconAlpha)
{
    GSTEXTURE *iconTex = thmGetTexture(iconId);
    int w = 0;
    int h = 18;
    u64 iconCol = GS_SETREG_RGBA(0x80, 0x80, 0x80, iconAlpha);

    if (iconTex && iconTex->Mem && iconTex->Height > 0) {
        w = (iconTex->Width * h) / iconTex->Height;
        rmDrawPixmap(iconTex, x, y, ALIGN_VCENTER | ALIGN_LEFT, w, h, 1, iconCol);
        x += rmWideScale(w) + 6;
    }

    x = fntRenderString(font, x, y, ALIGN_VCENTER | ALIGN_LEFT, 0, 0, text, textColor);
    return x;
}

int thmDrawAeroRightIconAndText(int iconId, const char *text, int font, int rightX, int y, u64 textColor, int iconAlpha)
{
    GSTEXTURE *iconTex = thmGetTexture(iconId);
    int iconW = 0;
    int iconH = 18;
    int gap = 6;
    int textW = rmUnScaleX(fntCalcDimensions(font, text));
    int groupX;
    u64 iconCol = GS_SETREG_RGBA(0x80, 0x80, 0x80, iconAlpha);

    if (iconTex && iconTex->Mem && iconTex->Height > 0)
        iconW = (iconTex->Width * iconH) / iconTex->Height;

    groupX = rightX - rmWideScale(iconW) - gap - textW;

    if (iconW > 0)
        rmDrawPixmap(iconTex, groupX, y, ALIGN_VCENTER | ALIGN_LEFT, iconW, iconH, 1, iconCol);

    fntRenderString(font, groupX + rmWideScale(iconW) + gap, y, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, text, textColor);
    return groupX;
}

static void drawAeroTopNavBar(int activeTab, const char *deviceLabel)
{
    const int barX = 34;
    const int barY = 22;
    const int barW = screenWidth - 68;
    const int barH = 44;
    const int navCY = barY + (barH / 2);
    const u64 activeTxt = AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80);
    const u64 idleTxt = AERO_FONT_RGBA(0x0A, 0x3A, 0x6A, 0x80);
    const u64 shoulderTxt = AERO_FONT_RGBA(0x0D, 0x4E, 0x86, 0x80);

    // Main frosted Frutiger Aero top navigation dock
    thmDrawAeroGlassPanel(barX, barY, barW, barH, 14,
                          GS_SETREG_RGBA(0xE6, 0xF8, 0xFF, 0x6A),
                          GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C),
                          0x3A);

    // L1 shoulder capsule
    thmDrawAeroGlassPanel(barX + 8, navCY - 12, 28, 24, 9,
                          GS_SETREG_RGBA(0xC6, 0xEE, 0xFF, 0x6E),
                          GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7A),
                          0x36);
    fntRenderString(gPS5SmallFont, barX + 22, navCY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "L1", shoulderTxt);

    // Games tab pill (0)
    thmDrawAeroPill(barX + 42, navCY - 16, 78, 32, activeTab == 0);
    fntRenderString(activeTab == 0 ? gPS5SemiBoldFont : gPS5RegFont, barX + 81, navCY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "Games",
                    activeTab == 0 ? activeTxt : idleTxt);

    // Apps tab pill (2)
    thmDrawAeroPill(barX + 125, navCY - 16, 64, 32, activeTab == 2);
    fntRenderString(activeTab == 2 ? gPS5SemiBoldFont : gPS5RegFont, barX + 157, navCY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "Apps",
                    activeTab == 2 ? activeTxt : idleTxt);

    // Files tab pill (3)
    thmDrawAeroPill(barX + 194, navCY - 16, 62, 32, activeTab == 3);
    fntRenderString(activeTab == 3 ? gPS5SemiBoldFont : gPS5RegFont, barX + 225, navCY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "Files",
                    activeTab == 3 ? activeTxt : idleTxt);

    // Settings tab pill (1)
    thmDrawAeroPill(barX + 261, navCY - 16, 88, 32, activeTab == 1);
    fntRenderString(activeTab == 1 ? gPS5SemiBoldFont : gPS5RegFont, barX + 305, navCY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "Settings",
                    activeTab == 1 ? activeTxt : idleTxt);

    // R1 shoulder capsule
    thmDrawAeroGlassPanel(barX + 355, navCY - 12, 28, 24, 9,
                          GS_SETREG_RGBA(0xC6, 0xEE, 0xFF, 0x6E),
                          GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7A),
                          0x36);
    fntRenderString(gPS5SmallFont, barX + 369, navCY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "R1", shoulderTxt);

    // Device / Connected Controller Count / PS2 Loader status pill on the right side
    {
        extern int gPS5XboxControllerConnected;
        int padCnt = 0;
        int pi;
        for (pi = 0; pi < padGetControllerCount(); pi++) {
            const pad_controller_state_t *st = padGetControllerState(pi);
            if (st != NULL && st->connected)
                padCnt++;
        }
        if (gPS5XboxControllerConnected && padCnt == 0)
            padCnt = 1;
        char badgeText[48];
        u64 badgeFill = GS_SETREG_RGBA(0x16, 0xBA, 0xB0, 0x74);
        if (gPS5XboxControllerConnected)
            badgeFill = GS_SETREG_RGBA(0x18, 0xC6, 0x86, 0x78);

        if (activeTab == 0 && deviceLabel != NULL && deviceLabel[0] != '\0') {
            if (padCnt > 0)
                snprintf(badgeText, sizeof(badgeText), "%s | %dP", deviceLabel, padCnt);
            else
                snprintf(badgeText, sizeof(badgeText), "%s", deviceLabel);
        } else if (gPS5XboxControllerConnected) {
            snprintf(badgeText, sizeof(badgeText), "XInput | %dP", padCnt > 0 ? padCnt : 1);
        } else if (padCnt > 0) {
            snprintf(badgeText, sizeof(badgeText), "PS2 | %dP", padCnt);
        } else {
            snprintf(badgeText, sizeof(badgeText), "PS2 AERO");
        }
        fntFitString(gPS5SmallFont, badgeText, 142);
        int textW = rmUnScaleX(fntCalcDimensions(gPS5SmallFont, badgeText));
        int badgeW = textW + 26;
        if (badgeW < 72) badgeW = 72;
        if (badgeW > 170) badgeW = 170;
        int badgeX = (barX + barW - 8) - badgeW;
        thmDrawAeroGlassPanel(badgeX, navCY - 13, badgeW, 26, 11,
                              badgeFill,
                              GS_SETREG_RGBA(0xEA, 0xFF, 0xFA, 0x7A),
                              0x44);
        // Cute glowing 2000s power/status gem dot inside badge
        rmDrawRoundedRect(badgeX + 7, navCY - 4, 8, 8, 4,
                          gPS5XboxControllerConnected ? GS_SETREG_RGBA(0x98, 0xFF, 0xB8, 0x80) : GS_SETREG_RGBA(0xC8, 0xFC, 0xFF, 0x78));
        fntRenderString(gPS5SmallFont, badgeX + 12 + (badgeW - 12) / 2, navCY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, badgeText,
                        AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));
    }
}

static void drawAeroFooterBar(void)
{
    thmDrawAeroGlassPanel(34, screenHeight - 66, screenWidth - 68, 38, 14,
                          GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x6E),
                          GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C),
                          0x34);
}

static void drawPS5SettingsRow(int rowX, int rightX, int y, const char *label, const char *value, int focused)
{
    int renderFont = focused && gPS5SemiBoldFont >= 0 ? gPS5SemiBoldFont : gPS5RegFont;
    u64 textCol = focused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0B, 0x3B, 0x6A, 0x80);
    u64 valCol = focused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x10, 0x64, 0x9E, 0x80);

    if (y < 88 || y > 394)
        return;

    if (focused) {
        thmDrawAeroPill(rowX - 18, y - 18, (rightX - rowX) + 36, 36, 1);
    } else {
        thmDrawAeroGlassPanel(rowX - 18, y - 17, (rightX - rowX) + 36, 34, 11,
                              GS_SETREG_RGBA(0xEA, 0xF9, 0xFF, 0x64),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x6E),
                              0x26);
    }

    fntRenderString(renderFont, rowX, y, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, label, textCol);
    fntRenderString(renderFont, rightX, y, ALIGN_RIGHT | ALIGN_VCENTER, 0, 0, value, valCol);
}

static const char *getPS5DeviceLabel(item_list_t *support)
{
    if (support == NULL)
        return "";

    if (support->mode == HDD_MODE)
        return "Internal HDD";

    if (support->mode == ETH_MODE)
        return "SMB";

    if (support->mode >= BDM_MODE && support->mode < ETH_MODE) {
        bdm_device_data_t *bdmData = (bdm_device_data_t *)support->priv;
        if (bdmData != NULL) {
            switch (bdmData->bdmDeviceType) {
                case BDM_TYPE_USB:
                    return "USB";
                case BDM_TYPE_SDC:
                    return "MX4SIO";
                case BDM_TYPE_ATA:
                    return "HDD GPT/MBR";
                case BDM_TYPE_ILINK:
                    return "iLink";
            }
        }
        return "BDM";
    }

    return "";
}

static void drawPS5DeviceLoadingOverlay(void)
{
    GSTEXTURE *loader = thmGetTexture(LOADER_ICON);
    int loaderSize = 18;
    int loaderX = (screenWidth - 48 - (loaderSize / 2)) * 4 / rmGetAspectWidth();
    int loaderY = screenHeight - 47;
    float angle = (float)guiFrameId * 0.08f;

    if (loader && loader->Mem)
        rmDrawRotatedPixmap(loader, loaderX, loaderY, loaderSize, loaderSize, angle, GS_SETREG_RGBA(0x0E, 0x8A, 0xE6, 0x80));
}

static void drawPS5SmbDialogOverlay(void)
{
    extern int gPS5SmbDialogState;
    extern int gPS5SmbDialogFocus;
    extern char gPS5SmbDialogMessage[128];

    if (gPS5SmbDialogState == 0)
        return;

    int dlgW = 460;
    int dlgH = 200;
    int dlgX = (screenWidth - dlgW) / 2;
    int dlgY = (screenHeight - dlgH) / 2;
    int btnY = dlgY + dlgH - 34;

    rmDrawRect(0, 0, screenWidth, screenHeight, GS_SETREG_RGBA(0x06, 0x38, 0x64, 0x4C));
    thmDrawAeroGlassPanel(dlgX, dlgY, dlgW, dlgH, 16,
                          GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x7A),
                          GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80),
                          0x3C);

    fntRenderString(gPS5HeaderFont, dlgX + 24, dlgY + 22, ALIGN_LEFT, 0, 0, "SMB Games", AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));

    if (gPS5SmbDialogState == 2) {
        GSTEXTURE *loader = thmGetTexture(LOADER_ICON);
        int loaderSize = 18;
        int loaderX = (dlgX + 34) * 4 / rmGetAspectWidth();
        int loaderY = dlgY + 90;
        float angle = (float)guiFrameId * 0.08f;
        if (loader && loader->Mem)
            rmDrawRotatedPixmap(loader, loaderX, loaderY, loaderSize, loaderSize, angle, GS_SETREG_RGBA(0x0D, 0x8E, 0xE8, 0x80));
        fntRenderString(gPS5RegFont, dlgX + 60, dlgY + 76, ALIGN_LEFT, dlgW - 84, 52, gPS5SmbDialogMessage, AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
    } else {
        fntRenderString(gPS5RegFont, dlgX + 24, dlgY + 72, ALIGN_LEFT, dlgW - 48, 68, gPS5SmbDialogMessage, AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
    }

    if (gPS5SmbDialogState == 1) {
        int yesX = dlgX + dlgW - 186;
        int noX = dlgX + dlgW - 96;
        thmDrawAeroPill(yesX, btnY - 16, 76, 32, gPS5SmbDialogFocus);
        fntRenderString(gPS5SmbDialogFocus ? gPS5SemiBoldFont : gPS5RegFont, yesX + 38, btnY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "Yes",
                        gPS5SmbDialogFocus ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
        thmDrawAeroPill(noX, btnY - 16, 76, 32, !gPS5SmbDialogFocus);
        fntRenderString(!gPS5SmbDialogFocus ? gPS5SemiBoldFont : gPS5RegFont, noX + 38, btnY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "No",
                        !gPS5SmbDialogFocus ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
    } else if (gPS5SmbDialogState == 3 || gPS5SmbDialogState == 4) {
        thmDrawAeroRightIconAndText(CIRCLE_ICON, "Close", gPS5SemiBoldFont, dlgX + dlgW - 24, btnY, AERO_FONT_RGBA(0x08, 0x38, 0x66, 0x80), 0x80);
    }
}

static void drawPS5SmbCheckDialogOverlay(void)
{
    extern int gPS5SmbCheckDialogState;
    extern char gPS5SmbCheckDialogMessage[256];

    if (gPS5SmbCheckDialogState == 0)
        return;

    int dlgW = 480;
    int dlgH = 216;
    int dlgX = (screenWidth - dlgW) / 2;
    int dlgY = (screenHeight - dlgH) / 2;
    int btnY = dlgY + dlgH - 34;

    rmDrawRect(0, 0, screenWidth, screenHeight, GS_SETREG_RGBA(0x06, 0x38, 0x64, 0x4C));
    thmDrawAeroGlassPanel(dlgX, dlgY, dlgW, dlgH, 16,
                          GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x7A),
                          GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80),
                          0x3C);

    fntRenderString(gPS5HeaderFont, dlgX + 24, dlgY + 22, ALIGN_LEFT, 0, 0, "Check SMB Connection", AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));

    if (gPS5SmbCheckDialogState == 1) {
        GSTEXTURE *loader = thmGetTexture(LOADER_ICON);
        int loaderSize = 18;
        int loaderX = (dlgX + dlgW - 28 - (loaderSize / 2)) * 4 / rmGetAspectWidth();
        int loaderY = dlgY + dlgH - 28 - (loaderSize / 2);
        float angle = (float)guiFrameId * 0.08f;
        if (loader && loader->Mem)
            rmDrawRotatedPixmap(loader, loaderX, loaderY, loaderSize, loaderSize, angle, GS_SETREG_RGBA(0x0D, 0x8E, 0xE8, 0x80));
        fntRenderString(gPS5RegFont, dlgX + 24, dlgY + 74, ALIGN_LEFT, dlgW - 48, 72, gPS5SmbCheckDialogMessage, AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
    } else {
        fntRenderString(gPS5RegFont, dlgX + 24, dlgY + 72, ALIGN_LEFT, dlgW - 48, 92, gPS5SmbCheckDialogMessage, AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
    }

    if (gPS5SmbCheckDialogState == 2 || gPS5SmbCheckDialogState == 3) {
        thmDrawAeroRightIconAndText(CIRCLE_ICON, "Close", gPS5SemiBoldFont, dlgX + dlgW - 24, btnY, AERO_FONT_RGBA(0x08, 0x38, 0x66, 0x80), 0x80);
    }
}

static void drawPS5SaveBusyOverlay(void)
{
    GSTEXTURE *loader;
    int loaderSize;
    int loaderX;
    int loaderY;
    float angle;

    if (!gPS5SaveBusyFrame || guiFrameId < (int)gPS5SaveBusyFrame || guiFrameId - (int)gPS5SaveBusyFrame >= 45) {
        if (gPS5SaveBusyFrame && guiFrameId - (int)gPS5SaveBusyFrame >= 45)
            gPS5SaveBusyFrame = 0;
        return;
    }

    loader = thmGetTexture(LOADER_ICON);
    loaderSize = 16;
    loaderX = 24 * 4 / rmGetAspectWidth();
    loaderY = screenHeight - 47;
    angle = (float)guiFrameId * 0.08f;

    if (loader && loader->Mem)
        rmDrawRotatedPixmap(loader, loaderX, loaderY, loaderSize, loaderSize, angle, GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x78));
}

static void clearNetCache(void)
{
    int i;
    gPS5CacheGeneration++;
    for (i = 0; i < gNetCacheCount; i++) {
        unloadPS5CoverTexture(&gNetCache[i]);
        unloadPS5LogoTexture(&gNetCache[i]);
    }
    gNetCacheCount = 0;
    gPS5UserHasNavigated = 0;
}

void ps5ClearCoverCache(void)
{
    clearNetCache();
}

void ps5RetryMissingCoverCache(void)
{
    int i;

    for (i = 0; i < gNetCacheCount; i++) {
        gNetCache[i].resolveTried = 0;
        if (gNetCache[i].coverPath[0] != '\0' && gNetCache[i].hasTex != 1)
            gNetCache[i].hasTex = 0;
        if (gNetCache[i].logoPath[0] != '\0' && gNetCache[i].hasLogoTex != 1)
            gNetCache[i].hasLogoTex = 0;
    }
}

int gPS5AlphaIdx = 0; // Global alphabet index (starts at '#')

static int ps5TitleMatchesAlpha(const char *title, int alphaIdx)
{
    char firstChar;

    if (alphaIdx <= 0)
        return 1;
    if (title == NULL || title[0] == '\0')
        return 0;

    firstChar = title[0];
    if (firstChar >= 'a' && firstChar <= 'z')
        firstChar -= 32;

    return firstChar >= 'A' && firstChar <= 'Z' && (firstChar - 'A' + 1) == alphaIdx;
}

void ps5JumpToAlphabetGame(int targetIdx)
{
    extern menu_list_t *menuGetSelectedItem(void);
    menu_list_t *selectedItem = menuGetSelectedItem();
    if (!selectedItem || !selectedItem->item || !selectedItem->item->submenu)
        return;
        
    submenu_list_t *curr = selectedItem->item->submenu;
    submenu_list_t *match = NULL;

    while (curr) {
        const char *title = submenuItemGetText(&curr->item);
        if (themeGameItemIsAvailable(selectedItem->item->userdata, curr->item.id) && ps5TitleMatchesAlpha(title, targetIdx)) {
            match = curr;
            break;
        }
        curr = curr->next;
    }

    if (match) {
        selectedItem->item->current = match;
        selectedItem->item->pagestart = match;
    }
}

void ps5MoveAlphabetGame(int direction)
{
    extern menu_list_t *menuGetSelectedItem(void);
    extern int gPS5SortMode;
    menu_list_t *selectedItem = menuGetSelectedItem();
    int idx;

    if (!selectedItem || !selectedItem->item || !selectedItem->item->submenu)
        return;

    if (gPS5SortMode == 0) {
        idx = gPS5AlphaIdx + (direction > 0 ? 1 : -1);
        if (idx < 0)
            idx = 0;
        else if (idx > 26)
            idx = 26;
        gPS5AlphaIdx = idx;
        ps5JumpToAlphabetGame(idx);
        return;
    }

    if (direction > 0) {
        for (idx = gPS5AlphaIdx + 1; idx <= 26; idx++) {
            submenu_list_t *curr = selectedItem->item->submenu;
            while (curr) {
                if (themeGameItemIsAvailable(selectedItem->item->userdata, curr->item.id) && ps5TitleMatchesAlpha(submenuItemGetText(&curr->item), idx)) {
                    gPS5AlphaIdx = idx;
                    ps5JumpToAlphabetGame(idx);
                    return;
                }
                curr = curr->next;
            }
        }
    } else if (direction < 0) {
        if (gPS5AlphaIdx <= 1) {
            gPS5AlphaIdx = 0;
            ps5JumpToAlphabetGame(0);
            return;
        }

        for (idx = gPS5AlphaIdx - 1; idx >= 1; idx--) {
            submenu_list_t *curr = selectedItem->item->submenu;
            while (curr) {
                if (themeGameItemIsAvailable(selectedItem->item->userdata, curr->item.id) && ps5TitleMatchesAlpha(submenuItemGetText(&curr->item), idx)) {
                    gPS5AlphaIdx = idx;
                    ps5JumpToAlphabetGame(idx);
                    return;
                }
                curr = curr->next;
            }
        }

        gPS5AlphaIdx = 0;
        ps5JumpToAlphabetGame(0);
    }
}


static void ps5RefreshUnresolvedCacheEntries(void)
{
    int i;
    for (i = 0; i < gNetCacheCount; i++) {
        if (!ps5StartupLooksResolved(gNetCache[i].startup) || gNetCache[i].hasTex == -1) {
            unloadPS5CoverTexture(&gNetCache[i]);
            unloadPS5LogoTexture(&gNetCache[i]);
            gNetCache[i].startup[0] = '\0';
            gNetCache[i].coverPath[0] = '\0';
            gNetCache[i].logoPath[0] = '\0';
            gNetCache[i].hasTex = 0;
            gNetCache[i].hasLogoTex = 0;
        }
    }
}

static void drawPS5Launcher(struct menu_list *menu, struct submenu_list *item, struct theme_element *elem)
{
    // Initialize Fonts and Mask Textures if not loaded
    initPS5MaskTextures();
    gPS5TextureFrame++;
    gPS5TextureLoadsThisFrame = 0;
    ps5CompleteAsyncTextureLoad();
    ps5RecoverTimedOutTextureLoad();
    if (gPS5ArtworkResolveDirty) {
        gPS5ArtworkResolveDirty = 0;
        ps5RefreshUnresolvedCacheEntries();
    }

    static unsigned int lastBdmEventGeneration = 0;
    static unsigned int pendingBdmEventGeneration = 0;
    static int bdmEventQuietFrames = 0;
    int bdmEventStable = 1;
    if (pendingBdmEventGeneration != gBdmEventGeneration) {
        pendingBdmEventGeneration = gBdmEventGeneration;
        bdmEventQuietFrames = 0;
        bdmEventStable = 0;
    } else if (lastBdmEventGeneration != pendingBdmEventGeneration) {
        if (bdmEventQuietFrames < 120) {
            bdmEventQuietFrames++;
            bdmEventStable = 0;
        } else {
            lastBdmEventGeneration = pendingBdmEventGeneration;
            clearNetCache();
        }
    }

    char *prefix = "";
    const char *deviceLabel = "";
    const char *selectedStartup = NULL;
    const char *selectedPrefix = "";
    int isUnplugged = 0;
    int allowDeviceProbe = 1;
    int selectedStableFrames = 0;
    if (item && gPS5ActiveTab == 0) {
        const char *startup = NULL;
        const char *selectedTitle = submenuItemGetText(&item->item);
        static char lastStableTitle[64] = "";
        static int stableFrameCounter = 0;
        int sourceId;
        item_list_t *list = resolveThemeGameItem(menu->item->userdata, item->item.id, &sourceId);
        if (list) {
            int isBdmMode = list->mode >= BDM_MODE && list->mode < ETH_MODE;
            deviceLabel = getPS5DeviceLabel(list);
            if (list->itemGetPrefix) {
                prefix = list->itemGetPrefix(list);
                selectedPrefix = prefix;
            }
            if (isBdmMode && (prefix == NULL || prefix[0] == '\0' || bdmIsUsbPathDisconnected(prefix))) {
                isUnplugged = 1;
            }
            if (!isUnplugged && list->itemGetStartup) {
                startup = list->itemGetStartup(list, sourceId);
                selectedStartup = startup;
            }
        }

        static int lastIsUnplugged = -1;
        if (isUnplugged != lastIsUnplugged) {
            lastIsUnplugged = isUnplugged;
        }

        if (strcmp(lastStableTitle, selectedTitle) != 0) {
            strncpy(lastStableTitle, selectedTitle, sizeof(lastStableTitle) - 1);
            lastStableTitle[sizeof(lastStableTitle) - 1] = '\0';
            stableFrameCounter = 0;
        } else if (stableFrameCounter < 90) {
            stableFrameCounter++;
        }
        selectedStableFrames = stableFrameCounter;

        if (list && bdmEventStable && list->itemGetCount(list) > 0 && !isUnplugged &&
            gPS5CarouselNavInterrupt <= 0 && selectedStableFrames >= PS5_LOGO_LOAD_DELAY_FRAMES) {
            triggerNetFetch(submenuItemGetText(&item->item), startup, prefix, allowDeviceProbe);
        }
    }

    // Top Frutiger Aero Glass Navigation Dock (drawn inside 4:3 CRT safe margins)
    if (gPS5ActiveTab == 0) {
        drawAeroTopNavBar(0, deviceLabel);
    }

    if (gPS5ActiveTab == 0) {
        int ps5FocusedGameAvailable = 0;

        // Detect if the game list has been refreshed, unmounted, or changed
        submenu_list_t *first_item = item;
        while (first_item && first_item->prev) {
            first_item = first_item->prev;
        }

        static char lastFirstItemTitle[64] = "";
        if (first_item) {
            const char *firstTitle = submenuItemGetText(&first_item->item);
            if (strcmp(lastFirstItemTitle, firstTitle) != 0) {
                clearNetCache();
                strncpy(lastFirstItemTitle, firstTitle, sizeof(lastFirstItemTitle) - 1);
                lastFirstItemTitle[sizeof(lastFirstItemTitle) - 1] = '\0';
            }
        } else {
            if (lastFirstItemTitle[0] != '\0') {
                clearNetCache();
                lastFirstItemTitle[0] = '\0';
            }
        }

        if (item) {
            // Optional subtle background game logo watermark
            static float logoAlpha = 0.0f;
            static char lastSelectedTitle[64] = "";
            const char *selTitle = submenuItemGetText(&item->item);
            int selectedVisibleInAlpha = ps5TitleMatchesAlpha(selTitle, gPS5AlphaIdx);
            extern int gPS5ShowCoverImages;
            extern int gPS5ShowGamesLogo;

            if (strcmp(lastSelectedTitle, selTitle) != 0) {
                logoAlpha = 0.0f;
                strncpy(lastSelectedTitle, selTitle, sizeof(lastSelectedTitle) - 1);
                lastSelectedTitle[sizeof(lastSelectedTitle) - 1] = '\0';
            } else if (gPS5CarouselNavInterrupt > 0) {
                logoAlpha = 0.0f;
            }

            if (gPS5ShowGamesLogo) {
                net_req_t *selCache = findNetCacheEntryForGame(selTitle, selectedStartup, selectedPrefix);

                if (!gPS5ShowGamesLogo || !selectedVisibleInAlpha) {
                    logoAlpha = 0.0f;
                } else if (selCache && selCache->logoPath[0] != '\0') {
                    selCache->lastLogoFrame = gPS5TextureFrame;
                    if (selCache->hasLogoTex == 0 && !isUnplugged && gPS5CarouselNavInterrupt <= 0 &&
                        selectedStableFrames >= PS5_LOGO_LOAD_DELAY_FRAMES && gPS5TextureLoadsThisFrame < PS5_MAX_TEXTURE_LOADS_PER_FRAME) {
                        gPS5TextureLoadsThisFrame++;
                        ps5QueueTextureLoad(selCache, 1);
                    }

                    if (selCache->hasLogoTex == 1) {
                        logoAlpha += (1.0f - logoAlpha) * 0.08f;

                        float logoAspect = 1.0f;
                        if (selCache->logoTex.Width > 0 && selCache->logoTex.Height > 0) {
                            logoAspect = (float)selCache->logoTex.Width / (float)selCache->logoTex.Height;
                        }

                        int lw = 240;
                        int lh = 110;
                        if (logoAspect < 2.2f) {
                            lw = (int)((float)lh * logoAspect);
                        } else {
                            lh = (int)((float)lw / logoAspect);
                        }

                        int alphaVal = (int)(logoAlpha * 72.0f);
                        if (alphaVal > 72) alphaVal = 72;
                        if (alphaVal < 0) alphaVal = 0;

                        rmDrawPixmap(&selCache->logoTex, 536, 386, ALIGN_BOTTOM | ALIGN_RIGHT, lw, lh, SCALING_RATIO, GS_SETREG_RGBA(0x80, 0x80, 0x80, alphaVal));
                    }
                }
            }

            // 2. Centered 4:3 Hero Horizontal Carousel of Glossy Crystal Game Cards
            submenu_list_t *first_item = item;
            while (first_item->prev) {
                first_item = first_item->prev;
            }

            submenu_list_t *count_curr = first_item;
            int selected_index = 0;
            int total_count = 0;
            submenu_list_t *selectedVisibleItem = NULL;

            while (count_curr) {
                const char *title = submenuItemGetText(&count_curr->item);
                if (themeGameItemIsAvailable(menu->item->userdata, count_curr->item.id) && ps5TitleMatchesAlpha(title, gPS5AlphaIdx)) {
                    if (count_curr == item) {
                        selected_index = total_count;
                        selectedVisibleItem = count_curr;
                    }
                    total_count++;
                }
                count_curr = count_curr->next;
            }

            if (selectedVisibleItem == NULL && total_count > 0) {
                count_curr = first_item;
                while (count_curr) {
                    const char *title = submenuItemGetText(&count_curr->item);
                    if (themeGameItemIsAvailable(menu->item->userdata, count_curr->item.id) && ps5TitleMatchesAlpha(title, gPS5AlphaIdx)) {
                        selectedVisibleItem = count_curr;
                        selected_index = 0;
                        break;
                    }
                    count_curr = count_curr->next;
                }
            }
            ps5FocusedGameAvailable = selectedVisibleItem != NULL && selectedVisibleItem == item;

            if (gPS5AnimPos < 0.0f) {
                gPS5AnimPos = selected_index;
            } else {
                static int lastSelectedIndex = -1;
                if (lastSelectedIndex != selected_index) {
                    lastSelectedIndex = selected_index;
                }

                if (total_count > 0 && gPS5AnimPos > (float)(total_count - 1))
                    gPS5AnimPos = (float)(total_count - 1);
                if (gPS5AnimPos < 0.0f)
                    gPS5AnimPos = 0.0f;
                gPS5AnimPos += (selected_index - gPS5AnimPos) * 0.32f;
                float diff = selected_index - gPS5AnimPos;
                if (diff < 0.0f) diff = -diff;
                if (diff < 0.0002f) {
                    gPS5AnimPos = selected_index;
                }
            }

            int centerIndex = (int)(gPS5AnimPos + 0.5f);
            int renderStart = centerIndex - 4;
            int renderEnd = centerIndex + 4;
            // True portrait PS2 DVD box art proportions (hero ~122x172, side ~84x118)
            int maxCardHeight = 172;
            int minCardHeight = 118;
            int maxCardWidth = ps5CarouselBoxWidthForHeight(maxCardHeight);
            float itemStep = (float)(maxCardWidth - 4);
            if (itemStep < 108.0f) itemStep = 108.0f;
            float carouselCenterX = 292.0f;
            int pass;

            if (renderStart < 0)
                renderStart = 0;
            if (renderEnd >= total_count)
                renderEnd = total_count - 1;

            // Prioritize loading the focused hero card's cover FIRST before side cards!
            if (selectedVisibleItem) {
                preparePS5CarouselCardMedia(menu, selectedVisibleItem, submenuItemGetText(&selectedVisibleItem->item), isUnplugged, allowDeviceProbe);
            }

            // Two-pass draw: pass 0 draws side cards, pass 1 draws the focused hero card on top with aura!
            for (pass = 0; pass < 2; pass++) {
                int idx = 0;
                count_curr = first_item;
                while (count_curr && total_count > 0) {
                    const char *gameTitleText = submenuItemGetText(&count_curr->item);
                    if (themeGameItemIsAvailable(menu->item->userdata, count_curr->item.id) && ps5TitleMatchesAlpha(gameTitleText, gPS5AlphaIdx)) {
                        if (idx >= renderStart && idx <= renderEnd) {
                            float distSigned = (float)idx - gPS5AnimPos;
                            float dist = fabsf(distSigned);
                            int isHeroPass = (dist < 0.5f);

                            if ((pass == 0 && !isHeroPass) || (pass == 1 && isHeroPass)) {
                                float t = 1.0f - dist;
                                if (t < 0.0f) t = 0.0f;
                                if (t > 1.0f) t = 1.0f;
                                t = t * t * (3.0f - 2.0f * t);

                                float cx = carouselCenterX + distSigned * itemStep;
                                submenu_list_t *curr_item = count_curr;
                                net_req_t *cacheEntry = NULL;
                                if (cx > -180.0f && cx < (float)(screenWidth + 180))
                                    cacheEntry = preparePS5CarouselCardMedia(menu, curr_item, gameTitleText, isUnplugged, allowDeviceProbe);

                                if (cx > -80.0f && cx < 570.0f) {
                                    int height = (int)((float)minCardHeight + t * (float)(maxCardHeight - minCardHeight));
                                    int width = ps5CarouselBoxWidthForHeight(height);
                                    int hw = width / 2;
                                    int x1 = (int)cx - hw;
                                    // Vertically center smaller DVD boxes along hero midline, with gentle float on focused box
                                    int floatOff = isHeroPass ? (int)(sinf((float)guiFrameId * 0.055f) * 3.0f) : 0;
                                    int y1 = 76 + (maxCardHeight - height) / 2 + floatOff;

                                    int cardAlpha = (int)(0x58 + t * (0x7C - 0x58));
                                    u8 cR, cG, cB, bR, bG, bB;
                                    int hasCover = 0;

                                    getGameColors(gameTitleText, &cR, &cG, &cB, &bR, &bG, &bB);

                                    if (cacheEntry && cacheEntry->state == 2 && cacheEntry->coverPath[0] != '\0')
                                        hasCover = (cacheEntry->hasTex == 1);

                                    // Radiant Frutiger Aero crystal halo behind the focused hero DVD case
                                    if (isHeroPass) {
                                        thmDrawAeroGlow((int)cx, y1 + height / 2, width + 66, height + 54,
                                                        GS_SETREG_RGBA(0xB8, 0xFA, 0xFF, 0x4A));
                                    }

                                    if (gPS5ShowCoverImages && hasCover && cacheEntry) {
                                        int bezelPad = isHeroPass ? 6 : 4;
                                        // Crystal-clear 2000s PS2 DVD jewel case frame
                                        thmDrawAeroGlassPanelWide(x1 - bezelPad, y1 - bezelPad, width + bezelPad * 2, height + bezelPad * 2, 11,
                                                                  GS_SETREG_RGBA(0xEE, 0xFA, 0xFF, isHeroPass ? 0x7E : 0x62),
                                                                  isHeroPass ? GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80) : GS_SETREG_RGBA(0xDC, 0xF6, 0xFF, 0x6A),
                                                                  isHeroPass ? 0x26 : 0x1A);
                                        rmDrawRoundedBoxCoverWide(&cacheEntry->coverTex, x1, y1, width, height, 6, isHeroPass);
                                    } else {
                                        // Cute glossy Frutiger Aero PS2 DVD case tile when no cover image is present
                                        int bezelPad = isHeroPass ? 5 : 3;
                                        int headerH = isHeroPass ? 18 : 13;
                                        thmDrawAeroGlassPanelWide(x1 - bezelPad, y1 - bezelPad, width + bezelPad * 2, height + bezelPad * 2, 11,
                                                                  GS_SETREG_RGBA(0xF0, 0xFB, 0xFF, isHeroPass ? 0x7A : 0x56),
                                                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, isHeroPass ? 0x80 : 0x62),
                                                                  0x18);
                                        thmDrawAeroGlassPanelWide(x1, y1, width, height, 8,
                                                                  GS_SETREG_RGBA(cR, cG, cB, cardAlpha),
                                                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x76),
                                                                  0x4C);
                                        // Classic PlayStation 2 DVD box header band on placeholder cases
                                        rmDrawRect(rmWideScale(x1 + 2), y1 + 2, rmWideScale(width - 4), headerH,
                                                   GS_SETREG_RGBA(0x06, 0x26, 0x56, isHeroPass ? 0x68 : 0x4E));
                                        fntRenderString(gPS5SmallFont, (int)cx, y1 + 2 + headerH / 2,
                                                        ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "PS2",
                                                        AERO_FONT_RGBA(0xD8, 0xF4, 0xFF, isHeroPass ? 0x80 : 0x64));

                                        // Extract initials cleanly
                                        char initials[8];
                                        int initCount = 0;
                                        const char *pStr = gameTitleText;

                                        if (strlen(pStr) > 5 && pStr[4] == '_') {
                                            pStr += 5;
                                            while (*pStr && (*pStr == '_' || *pStr == '-' || *pStr == '.' || (*pStr >= '0' && *pStr <= '9'))) {
                                                pStr++;
                                            }
                                        }

                                        while (*pStr && initCount < 4) {
                                            if ((*pStr >= 'A' && *pStr <= 'Z') || (*pStr >= '0' && *pStr <= '9')) {
                                                initials[initCount++] = *pStr;
                                            } else if (*pStr >= 'a' && *pStr <= 'z') {
                                                if (pStr == gameTitleText || *(pStr - 1) == ' ' || *(pStr - 1) == '_' || *(pStr - 1) == '-') {
                                                    initials[initCount++] = *pStr - 32;
                                                }
                                            }
                                            pStr++;
                                        }

                                        if (initCount == 0 && gameTitleText[0] != '\0') {
                                            strncpy(initials, "PS2", sizeof(initials));
                                            initCount = 3;
                                        }
                                        if (initCount > 0) {
                                            initials[initCount] = '\0';
                                            thmDrawAeroTextShadow(isHeroPass ? gPS5TitleFont : gPS5HeaderFont,
                                                                  (int)cx, y1 + headerH + (height - headerH) / 2,
                                                                  ALIGN_CENTER | ALIGN_VCENTER, 0, 0, initials,
                                                                  AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80),
                                                                  AERO_FONT_RGBA(0x06, 0x36, 0x66, 0x52));
                                        }
                                    }
                                }
                            }
                        }
                        idx++;
                        if (idx > renderEnd)
                            break;
                    }
                    count_curr = count_curr->next;
                }
            }

            // 3. Dynamic Harmonic Sky Aura Color
            u8 cardR, cardG, cardB, bgR, bgG, bgB;
            getGameColors(selectedVisibleItem ? submenuItemGetText(&selectedVisibleItem->item) : "", &cardR, &cardG, &cardB, &bgR, &bgG, &bgB);
            gPS5BgColorR = selectedVisibleItem ? bgR : 0;
            gPS5BgColorG = selectedVisibleItem ? bgG : 0;
            gPS5BgColorB = selectedVisibleItem ? bgB : 0;

            // 4. Frosted Frutiger Aero Game Info Card (centered & generously sized for 4:3 TV!)
            if (selectedVisibleItem) {
                const char *fullTitle = submenuItemGetText(&selectedVisibleItem->item);
                char displayTitle[96];
                char devText[64];
                char countBadge[32];
                int infoX = 34;
                int infoY = 266;
                int infoW = 514;
                int infoH = 128;
                int titleFont = gPS5TitleFont;
                int sourceId;
                item_list_t *support = resolveThemeGameItem(menu->item->userdata, selectedVisibleItem->item.id, &sourceId);
                const char *startup = NULL;

                if (support && support->itemGetStartup && !isUnplugged) {
                    startup = support->itemGetStartup(support, sourceId);
                }

                thmDrawAeroGlassPanel(infoX, infoY, infoW, infoH, 16,
                                      GS_SETREG_RGBA(0xEA, 0xFA, 0xFF, 0x6E),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7E),
                                      0x3A);

                // Retro 2000s spinning PlayStation optical mini-disc emblem on the left!
                if (gAeroDiscTex.Mem) {
                    int discCX = infoX + 38;
                    int discCY = infoY + 42;
                    float discAngle = (float)guiFrameId * 0.032f;
                    thmDrawAeroGlow(discCX, discCY, 56, 56, GS_SETREG_RGBA(0x88, 0xF2, 0xFF, 0x38));
                    rmDrawRotatedPixmap(&gAeroDiscTex, discCX, discCY, 40, 40, discAngle, gDefaultCol);
                }

                strncpy(displayTitle, fullTitle, sizeof(displayTitle) - 1);
                displayTitle[sizeof(displayTitle) - 1] = '\0';
                if (rmUnScaleX(fntCalcDimensions(titleFont, displayTitle)) > infoW - 92) {
                    titleFont = gPS5HeaderFont;
                }
                fntFitString(titleFont, displayTitle, infoW - 92);

                // Crisp title with subtle luminous aqua-white emboss highlight
                fntRenderString(titleFont, infoX + 70, infoY + 25, ALIGN_LEFT, infoW - 92, 50, displayTitle,
                                AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x54));
                fntRenderString(titleFont, infoX + 70, infoY + 24, ALIGN_LEFT, infoW - 92, 50, displayTitle,
                                AERO_FONT_RGBA(0x06, 0x2D, 0x56, 0x80));

                // Glossy PS2 badge pill + cute 2000s PlayStation pastel gem dots
                thmDrawAeroGlassPanel(infoX + 20, infoY + 78, 52, 26, 10,
                                      GS_SETREG_RGBA(0x0C, 0x88, 0xE8, 0x78),
                                      GS_SETREG_RGBA(0xEA, 0xFA, 0xFF, 0x7C),
                                      0x4A);
                fntRenderString(gPS5SmallFont, infoX + 46, infoY + 91, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "PS2",
                                AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));

                // 4 tiny pastel PlayStation crystal dots (mint, coral, sky, lilac)
                rmDrawRoundedRect(infoX + 80, infoY + 87, 8, 8, 4, GS_SETREG_RGBA(0x36, 0xD8, 0x9C, 0x78));
                rmDrawRoundedRect(infoX + 91, infoY + 87, 8, 8, 4, GS_SETREG_RGBA(0xFA, 0x6C, 0x8C, 0x78));
                rmDrawRoundedRect(infoX + 102, infoY + 87, 8, 8, 4, GS_SETREG_RGBA(0x38, 0xA8, 0xFF, 0x78));
                rmDrawRoundedRect(infoX + 113, infoY + 87, 8, 8, 4, GS_SETREG_RGBA(0xC8, 0x7A, 0xF8, 0x78));

                // Developer name
                strncpy(devText, getGameDeveloper(startup, fullTitle), sizeof(devText) - 1);
                devText[sizeof(devText) - 1] = '\0';
                fntFitString(gPS5SemiBoldFont, devText, infoW - 246);
                fntRenderString(gPS5SemiBoldFont, infoX + 128, infoY + 91, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, devText,
                                AERO_FONT_RGBA(0x0E, 0x58, 0x8E, 0x80));

                // Glossy Game Counter Pill (e.g. "3 / 24")
                snprintf(countBadge, sizeof(countBadge), "%d / %d", selected_index + 1, total_count);
                {
                    int cw = rmUnScaleX(fntCalcDimensions(gPS5SmallFont, countBadge)) + 24;
                    if (cw < 68) cw = 68;
                    int cxBadge = infoX + infoW - 20 - cw;
                    thmDrawAeroGlassPanel(cxBadge, infoY + 78, cw, 26, 10,
                                          GS_SETREG_RGBA(0x18, 0xBC, 0xAE, 0x74),
                                          GS_SETREG_RGBA(0xEA, 0xFF, 0xFA, 0x7A),
                                          0x46);
                    fntRenderString(gPS5SmallFont, cxBadge + cw / 2, infoY + 91, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, countBadge,
                                    AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));
                }
            } else {
                thmDrawAeroGlassPanel(120, 198, 400, 96, 16,
                                      GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x70),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C),
                                      0x3A);
                fntRenderString(gPS5HeaderFont, 320, 246, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "NO GAMES FOUND",
                                AERO_FONT_RGBA(0x0A, 0x42, 0x74, 0x80));
            }
        } else {
            thmDrawAeroGlassPanel(120, 198, 400, 96, 16,
                                  GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x70),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C),
                                  0x3A);
            fntRenderString(gPS5HeaderFont, 320, 246, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "NO GAMES FOUND",
                            AERO_FONT_RGBA(0x0A, 0x42, 0x74, 0x80));
        }

        // Bottom Frosted Aero Footer Dock with larger glossy PlayStation icons
        drawAeroFooterBar();
        {
            int helperY = screenHeight - 47;
            extern int gSelectButton;
            int playIcon = gSelectButton == KEY_CIRCLE ? CIRCLE_ICON : CROSS_ICON;
            u64 actionColor = ps5FocusedGameAvailable ? AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80) : AERO_FONT_RGBA(0x52, 0x7A, 0x9C, 0x58);
            int actionAlpha = ps5FocusedGameAvailable ? 0x80 : 0x48;
            int nextX = thmDrawAeroIconAndText(playIcon, "Play", gPS5SemiBoldFont, 54, helperY, actionColor, actionAlpha);
            nextX = thmDrawAeroIconAndText(SQUARE_ICON, "Refresh", gPS5SemiBoldFont, nextX + 24, helperY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
            thmDrawAeroIconAndText(TRIANGLE_ICON, "Options", gPS5SemiBoldFont, nextX + 24, helperY, actionColor, actionAlpha);
            thmDrawAeroRightIconAndText(START_ICON, "Advanced", gPS5SemiBoldFont, screenWidth - 54, helperY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
        }

        // 5. Right Vertical Frutiger Aero Glass Alphabet Capsule (safely inside 4:3 CRT margin!)
        if (item) {
            static const char *gPS5AlphaChars = "#ABCDEFGHIJKLMNOPQRSTUVWXYZ";
            extern int gPS5AlphaIdx;
            static float gPS5AlphaAnimPos = 0.0f;

            if (!gPS5UserHasNavigated) {
                if (getKeyPressed(KEY_UP) || getKeyPressed(KEY_DOWN) ||
                    getKeyPressed(KEY_LEFT) || getKeyPressed(KEY_RIGHT) ||
                    getKeyPressed(KEY_L1) || getKeyPressed(KEY_R1) ||
                    getKeyPressed(KEY_L2) || getKeyPressed(KEY_R2)) {
                    gPS5UserHasNavigated = 1;
                }
            }

            gPS5AlphaAnimPos += ((float)gPS5AlphaIdx - gPS5AlphaAnimPos) * 0.22f;

            {
                int capX = 560;
                int capY = 82;
                int capW = 46;
                int capH = 316;
                int alphabetX = capX + (capW / 2);
                int i;

                thmDrawAeroGlassPanel(capX, capY, capW, capH, 16,
                                      GS_SETREG_RGBA(0xE6, 0xF8, 0xFF, 0x64),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7A),
                                      0x30);

                for (i = 0; i < 27; i++) {
                    float diff = (float)i - gPS5AlphaAnimPos;
                    float absDiff = fabsf(diff);

                    if (absDiff < 3.6f) {
                        float charY = 240.0f + diff * 34.0f;
                        int alphaVal = (int)((1.0f - (absDiff / 3.6f)) * 128.0f);
                        if (alphaVal < 0) alphaVal = 0;
                        if (alphaVal > 128) alphaVal = 128;

                        char letterStr[2] = { gPS5AlphaChars[i], '\0' };

                        if (i == gPS5AlphaIdx) {
                            thmDrawAeroPill(capX + 6, (int)charY - 16, capW - 12, 32, 1);
                            fntRenderString(gPS5HeaderFont, alphabetX, (int)charY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, letterStr,
                                            AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, alphaVal));
                        } else {
                            fntRenderString(gPS5SmallFont, alphabetX, (int)charY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, letterStr,
                                            AERO_FONT_RGBA(0x0B, 0x48, 0x7A, alphaVal));
                        }
                    }
                }
            }
        }
        if ((gPS5TextureFrame % 30) == 0)
            sweepPS5TextureCache();

        if (gPS5RefreshBusyFrame && guiFrameId - (int)gPS5RefreshBusyFrame >= 90)
            gPS5RefreshBusyFrame = 0;

        {
            extern volatile int gPS5SmbUiLoading;
            if (bdmIsDeviceLoading() || gPS5SmbUiLoading || (gPS5RefreshBusyFrame && guiFrameId >= (int)gPS5RefreshBusyFrame))
                drawPS5DeviceLoadingOverlay();
        }
        if (gPS5CarouselNavInterrupt > 0)
            gPS5CarouselNavInterrupt--;
        drawPS5SmbDialogOverlay();
        drawPS5SmbCheckDialogOverlay();
    } else if (gPS5ActiveTab == 2) {
        extern volatile int gPS5AppsLoading;
        extern int gPS5AppsSelected;
        extern int gPS5AppsItemCount;
        extern int gPS5AppsGroupCount;
        extern ps5_app_item_t gPS5Apps[PS5_APPS_MAX_ITEMS];
        extern ps5_app_group_t gPS5AppGroups[PS5_APPS_MAX_GROUPS];
        int listTop = 78;
        int listBottom = 368;
        int footerY = screenHeight - 47;
        int rowX = 66;
        int rowY = 104;
        int rowStep = 36;
        int rowIndex = 0;
        int selectedRow = 0;
        int scrollOffset = 0;
        int g, i;

        gPS5BgColorR = 0;
        gPS5BgColorG = 0;
        gPS5BgColorB = 0;
        thmDrawAeroBackground();
        drawAeroTopNavBar(2, NULL);

        // Frosted Aero Glass Container for Apps List
        thmDrawAeroGlassPanel(34, listTop, screenWidth - 68, listBottom - listTop, 16,
                              GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x6A),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C),
                              0x32);

        for (g = 0; g < gPS5AppsGroupCount; g++) {
            if (gPS5AppGroups[g].count <= 0)
                continue;
            rowIndex++;
            for (i = 0; i < gPS5AppsItemCount; i++) {
                if (gPS5Apps[i].group == g) {
                    if (i == gPS5AppsSelected)
                        selectedRow = rowIndex;
                    rowIndex++;
                }
            }
        }

        if (rowY + selectedRow * rowStep > listBottom - 34)
            scrollOffset = rowY + selectedRow * rowStep - (listBottom - 34);
        else if (rowY + selectedRow * rowStep < listTop + 28)
            scrollOffset = rowY + selectedRow * rowStep - (listTop + 28);
        rowY -= scrollOffset;

        rowIndex = 0;
        for (g = 0; g < gPS5AppsGroupCount; g++) {
            int y;

            if (gPS5AppGroups[g].count <= 0)
                continue;

            y = rowY + rowIndex * rowStep;
            if (y >= listTop + 18 && y <= listBottom - 18) {
                char hdr[48];
                int hdrW;
                snprintf(hdr, sizeof(hdr), "%s  (%d)", gPS5AppGroups[g].title, gPS5AppGroups[g].count);
                hdrW = rmUnScaleX(fntCalcDimensions(gPS5SmallFont, hdr)) + 24;
                if (hdrW > screenWidth - 110) hdrW = screenWidth - 110;
                thmDrawAeroGlassPanel(48, y - 12, hdrW, 24, 10,
                                      GS_SETREG_RGBA(0xC0, 0xEC, 0xFF, 0x6A),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7A), 0x32);
                fntRenderString(gPS5SmallFont, 60, y, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, hdr,
                                AERO_FONT_RGBA(0x06, 0x4C, 0x86, 0x80));
            }
            rowIndex++;

            for (i = 0; i < gPS5AppsItemCount; i++) {
                if (gPS5Apps[i].group == g) {
                    int focused = i == gPS5AppsSelected;
                    char name[PS5_APPS_NAME_MAX];

                    y = rowY + rowIndex * rowStep;
                    if (y >= listTop + 18 && y <= listBottom - 18) {
                        strncpy(name, gPS5Apps[i].name, sizeof(name) - 1);
                        name[sizeof(name) - 1] = '\0';
                        fntFitString(focused ? gPS5SemiBoldFont : gPS5RegFont, name, screenWidth - rowX - 88);
                        if (focused) {
                            thmDrawAeroPill(48, y - 15, screenWidth - 96, 30, 1);
                            if (gAeroDiscTex.Mem)
                                rmDrawRotatedPixmap(&gAeroDiscTex, 66, y, 20, 20, (float)guiFrameId * 0.05f, gDefaultCol);
                        }
                        fntRenderString(focused ? gPS5SemiBoldFont : gPS5RegFont, focused ? rowX + 18 : rowX, y, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, name,
                                        focused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
                    }
                    rowIndex++;
                }
            }
        }

        if (!gPS5AppsLoading && gPS5AppsItemCount <= 0) {
            fntRenderString(gPS5HeaderFont, 320, 224, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "NO APPS FOUND",
                            AERO_FONT_RGBA(0x0A, 0x42, 0x74, 0x72));
        }

        // Cute frosted path ribbon showing exact partition & path of highlighted ELF
        thmDrawAeroGlassPanel(34, 374, screenWidth - 68, 28, 10,
                              GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x68),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x78), 0x26);
        if (gPS5AppsItemCount > 0 && gPS5AppsSelected >= 0 && gPS5AppsSelected < gPS5AppsItemCount) {
            char pathDisp[PS5_APPS_PATH_MAX];
            strncpy(pathDisp, gPS5Apps[gPS5AppsSelected].path, sizeof(pathDisp) - 1);
            pathDisp[sizeof(pathDisp) - 1] = '\0';
            fntFitString(gPS5SmallFont, pathDisp, screenWidth - 104);
            fntRenderString(gPS5SmallFont, 52, 388, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, pathDisp,
                            AERO_FONT_RGBA(0x0B, 0x52, 0x88, 0x80));
        } else if (gPS5AppsLoading) {
            fntRenderString(gPS5SmallFont, 52, 388, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "Scanning MC0, MC1, USB, MX4SIO, HDD, SMB...",
                            AERO_FONT_RGBA(0x0B, 0x52, 0x88, 0x80));
        }

        drawAeroFooterBar();
        {
            int hasApps = (!gPS5AppsLoading && gPS5AppsItemCount > 0);
            int smbReady = ps5StoreIsSmbReady();
            int nextX = thmDrawAeroIconAndText(CROSS_ICON, "Open", gPS5SemiBoldFont, 54, footerY,
                                               hasApps ? AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80) : AERO_FONT_RGBA(0x52, 0x7A, 0x9C, 0x58),
                                               hasApps ? 0x80 : 0x48);
            nextX = thmDrawAeroIconAndText(SQUARE_ICON, "Refresh", gPS5SemiBoldFont, nextX + 22, footerY,
                                           AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
            thmDrawAeroRightIconAndText(TRIANGLE_ICON, smbReady ? "Homebrew Store" : "Store (SMB Off)", gPS5SemiBoldFont,
                                        screenWidth - 54, footerY,
                                        smbReady ? AERO_FONT_RGBA(0x0A, 0x5A, 0x88, 0x80) : AERO_FONT_RGBA(0x58, 0x7E, 0x9C, 0x54),
                                        smbReady ? 0x80 : 0x44);
        }

        // Apps Toast Notification (e.g. Store requires SMB)
        if (gPS5AppsToastFrame && guiFrameId >= (int)gPS5AppsToastFrame && guiFrameId - (int)gPS5AppsToastFrame < 140) {
            int tw = rmUnScaleX(fntCalcDimensions(gPS5SmallFont, gPS5AppsToast)) + 36;
            if (tw < 220) tw = 220;
            if (tw > 500) tw = 500;
            int tx = (screenWidth - tw) / 2;
            int ty = 328;
            thmDrawAeroGlassPanel(tx, ty, tw, 36, 12,
                                  GS_SETREG_RGBA(0x0E, 0x7A, 0xBA, 0x7B),
                                  GS_SETREG_RGBA(0xEA, 0xFA, 0xFF, 0x80), 0x42);
            fntRenderString(gPS5SmallFont, tx + tw / 2, ty + 18, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, gPS5AppsToast,
                            AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));
        } else if (gPS5AppsToastFrame && guiFrameId - (int)gPS5AppsToastFrame >= 140) {
            gPS5AppsToastFrame = 0;
        }

        // Built-in Frutiger Aero PS2 Homebrew Store Overlay (SMB Only)
        if (gPS5StoreOpen) {
            int storeCount = 0;
            const ps5_store_entry_t *catalog = ps5StoreGetCatalog(&storeCount);
            int sTop = 74;
            int sBottom = 368;
            int sRowY = 98;
            int sRowStep = 38;
            int sScroll = 0;
            int sIdx;

            rmDrawRect(0, 0, screenWidth, screenHeight, GS_SETREG_RGBA(0x04, 0x2E, 0x56, 0x44));
            thmDrawAeroGlassPanel(34, 22, screenWidth - 68, 44, 14,
                                  GS_SETREG_RGBA(0xE8, 0xFA, 0xFF, 0x78),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x3A);
            fntRenderString(gPS5HeaderFont, 54, 44, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "PS2 Homebrew Store",
                            AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));
            thmDrawAeroGlassPanel(screenWidth - 184, 31, 134, 26, 10,
                                  GS_SETREG_RGBA(0x14, 0xB8, 0x98, 0x78),
                                  GS_SETREG_RGBA(0xE8, 0xFF, 0xFA, 0x80), 0x42);
            fntRenderString(gPS5SmallFont, screenWidth - 117, 44, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "Save -> SMB",
                            AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));

            thmDrawAeroGlassPanel(34, sTop, screenWidth - 68, sBottom - sTop, 16,
                                  GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x74),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x30);

            if (sRowY + gPS5StoreSelected * sRowStep > sBottom - 34)
                sScroll = sRowY + gPS5StoreSelected * sRowStep - (sBottom - 34);
            else if (sRowY + gPS5StoreSelected * sRowStep < sTop + 26)
                sScroll = sRowY + gPS5StoreSelected * sRowStep - (sTop + 26);
            sRowY -= sScroll;

            for (sIdx = 0; sIdx < storeCount; sIdx++) {
                int sy = sRowY + sIdx * sRowStep;
                int focused = (sIdx == gPS5StoreSelected);
                const ps5_store_entry_t *ent = &catalog[sIdx];
                u64 catCol = GS_SETREG_RGBA(0x14, 0x9A, 0xE6, 0x7A);
                char sizeBuf[24];

                if (sy < sTop + 18 || sy > sBottom - 18)
                    continue;

                if (strcmp(ent->category, "EMU") == 0)
                    catCol = GS_SETREG_RGBA(0x8A, 0x64, 0xE6, 0x7A);
                else if (strcmp(ent->category, "GAME") == 0)
                    catCol = GS_SETREG_RGBA(0x18, 0xBC, 0x88, 0x7A);
                else if (strcmp(ent->category, "SYS") == 0)
                    catCol = GS_SETREG_RGBA(0xEA, 0x6E, 0x78, 0x7A);

                if (focused)
                    thmDrawAeroPill(46, sy - 16, screenWidth - 92, 32, 1);

                thmDrawAeroGlassPanel(54, sy - 10, 44, 20, 7,
                                      focused ? GS_SETREG_RGBA(0xF0, 0xFC, 0xFF, 0x7E) : catCol,
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7E), 0x36);
                fntRenderString(gPS5SmallFont, 76, sy, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, ent->category,
                                focused ? AERO_FONT_RGBA(0x06, 0x4C, 0x8E, 0x80) : AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));

                fntRenderString(focused ? gPS5SemiBoldFont : gPS5RegFont, 108, sy, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, ent->name,
                                focused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0A, 0x3A, 0x6A, 0x80));

                if (gPS5StoreInstalled[sIdx]) {
                    thmDrawAeroGlassPanel(screenWidth - 190, sy - 10, 70, 20, 8,
                                          GS_SETREG_RGBA(0x16, 0xBC, 0x82, 0x7C),
                                          GS_SETREG_RGBA(0xE8, 0xFF, 0xF4, 0x80), 0x3E);
                    fntRenderString(gPS5SmallFont, screenWidth - 155, sy, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "SAVED",
                                    AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));
                }

                if (ent->sizeKb >= 1024)
                    snprintf(sizeBuf, sizeof(sizeBuf), "%.1f MB", (float)ent->sizeKb / 1024.0f);
                else
                    snprintf(sizeBuf, sizeof(sizeBuf), "%u KB", ent->sizeKb);
                fntRenderString(gPS5SmallFont, screenWidth - 56, sy, ALIGN_RIGHT | ALIGN_VCENTER, 0, 0, sizeBuf,
                                focused ? AERO_FONT_RGBA(0xE8, 0xFA, 0xFF, 0x80) : AERO_FONT_RGBA(0x16, 0x5C, 0x90, 0x80));
            }

            // Description Ribbon
            thmDrawAeroGlassPanel(34, 374, screenWidth - 68, 28, 10,
                                  GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x74),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7E), 0x26);
            if (gPS5StoreSelected >= 0 && gPS5StoreSelected < storeCount) {
                char descLine[128];
                snprintf(descLine, sizeof(descLine), "%s  (smb0:APPS\\%s)", catalog[gPS5StoreSelected].desc, catalog[gPS5StoreSelected].folder);
                fntFitString(gPS5SmallFont, descLine, screenWidth - 104);
                fntRenderString(gPS5SmallFont, 52, 388, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, descLine,
                                AERO_FONT_RGBA(0x0B, 0x52, 0x88, 0x80));
            }

            drawAeroFooterBar();
            thmDrawAeroIconAndText(CROSS_ICON, "Download & Install", gPS5SemiBoldFont, 54, footerY,
                                   AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
            thmDrawAeroRightIconAndText(CIRCLE_ICON, "Close", gPS5SemiBoldFont, screenWidth - 54, footerY,
                                        AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);

            // Download / Extract / Result Modal
            if (gPS5StoreState != 0) {
                int dlgW = 468;
                int dlgH = 162;
                int dlgX = (screenWidth - dlgW) / 2;
                int dlgY = (screenHeight - dlgH) / 2;
                char msg[128];

                rmDrawRect(0, 0, screenWidth, screenHeight, GS_SETREG_RGBA(0x04, 0x2A, 0x4E, 0x4C));
                thmDrawAeroGlassPanel(dlgX, dlgY, dlgW, dlgH, 16,
                                      GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x7D),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x3C);

                fntRenderString(gPS5HeaderFont, dlgX + 24, dlgY + 24, ALIGN_LEFT, 0, 0,
                                gPS5StoreState == 1 ? "Installing Homebrew" : (gPS5StoreState == 2 ? "Install Complete!" : "Store Notice"),
                                gPS5StoreState == 3 ? AERO_FONT_RGBA(0xA8, 0x20, 0x3A, 0x80) : AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));

                strncpy(msg, gPS5StoreStatusMsg, sizeof(msg) - 1);
                msg[sizeof(msg) - 1] = '\0';
                fntFitString(gPS5RegFont, msg, dlgW - 48);
                fntRenderString(gPS5RegFont, dlgX + 24, dlgY + 62, ALIGN_LEFT, dlgW - 48, 36, msg,
                                AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));

                if (gPS5StoreState == 1 || gPS5StoreState == 2) {
                    int trackX = dlgX + 24;
                    int trackY = dlgY + 102;
                    int trackW = dlgW - 48;
                    int trackH = 14;
                    int pct = gPS5StoreProgress;
                    if (pct < 0) pct = 0;
                    if (pct > 100) pct = 100;
                    thmDrawAeroGlassPanel(trackX, trackY, trackW, trackH, 7,
                                          GS_SETREG_RGBA(0xC2, 0xE6, 0xF8, 0x78),
                                          GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x26);
                    if (pct > 0) {
                        int barW = (trackW * pct) / 100;
                        if (barW < 10) barW = 10;
                        thmDrawAeroGlassPanel(trackX, trackY, barW, trackH, 7,
                                              GS_SETREG_RGBA(0x14, 0xC6, 0xA8, 0x7C),
                                              GS_SETREG_RGBA(0xEC, 0xFF, 0xFA, 0x80), 0x4E);
                    }
                }

                thmDrawAeroRightIconAndText(CIRCLE_ICON, gPS5StoreState == 1 ? "Cancel" : "OK", gPS5SemiBoldFont,
                                            dlgX + dlgW - 24, dlgY + dlgH - 22,
                                            AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
            }
        }

        if (gPS5AppsLoading)
            drawPS5DeviceLoadingOverlay();
    } else if (gPS5ActiveTab == 3) {
        int pathBarY = 74;
        int listTop = 108;
        int listBottom = 402;
        int footerY = screenHeight - 47;
        int rowX = 62;
        int rowY = 130;
        int rowStep = 34;
        int scrollOffset = 0;
        int i;

        gPS5BgColorR = 0;
        gPS5BgColorG = 0;
        gPS5BgColorB = 0;
        thmDrawAeroBackground();
        drawAeroTopNavBar(3, NULL);

        // Path Breadcrumb & Clipboard Frosted Ribbon
        thmDrawAeroGlassPanel(34, pathBarY, screenWidth - 68, 28, 10,
                              GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x72),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7E), 0x30);
        {
            char pathLabel[PS5_FILES_PATH_MAX + 16];
            int maxPathW = (gPS5FilesClipMode != 0) ? (screenWidth - 260) : (screenWidth - 104);
            if (gPS5FilesCurrentPath[0] == '\0')
                snprintf(pathLabel, sizeof(pathLabel), "Devices (Root)");
            else
                snprintf(pathLabel, sizeof(pathLabel), "%s", gPS5FilesCurrentPath);
            fntFitString(gPS5SmallFont, pathLabel, maxPathW);
            fntRenderString(gPS5SmallFont, 50, pathBarY + 14, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, pathLabel,
                            AERO_FONT_RGBA(0x06, 0x42, 0x76, 0x80));

            if (gPS5FilesClipMode != 0 && gPS5FilesClipName[0] != '\0') {
                char clipBadge[64];
                int cw;
                snprintf(clipBadge, sizeof(clipBadge), "%s: %s", gPS5FilesClipMode == 2 ? "Cut" : "Copy", gPS5FilesClipName);
                fntFitString(gPS5SmallFont, clipBadge, 146);
                cw = rmUnScaleX(fntCalcDimensions(gPS5SmallFont, clipBadge)) + 18;
                if (cw > 164) cw = 164;
                thmDrawAeroGlassPanel(screenWidth - 42 - cw, pathBarY + 3, cw, 22, 8,
                                      GS_SETREG_RGBA(0x18, 0xBC, 0x9C, 0x78),
                                      GS_SETREG_RGBA(0xE8, 0xFF, 0xF8, 0x80), 0x3A);
                fntRenderString(gPS5SmallFont, screenWidth - 42 - cw / 2, pathBarY + 14, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, clipBadge,
                                AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));
            }
        }

        // Main Frosted Aero File List Container
        thmDrawAeroGlassPanel(34, listTop, screenWidth - 68, listBottom - listTop, 16,
                              GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x6A),
                              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x30);

        if (rowY + gPS5FilesSelected * rowStep > listBottom - 30)
            scrollOffset = rowY + gPS5FilesSelected * rowStep - (listBottom - 30);
        else if (rowY + gPS5FilesSelected * rowStep < listTop + 24)
            scrollOffset = rowY + gPS5FilesSelected * rowStep - (listTop + 24);
        rowY -= scrollOffset;

        for (i = 0; i < gPS5FilesItemCount; i++) {
            int y = rowY + i * rowStep;
            int focused = (i == gPS5FilesSelected);
            ps5_file_item_t *it = &gPS5Files[i];

            if (y < listTop + 18 || y > listBottom - 18)
                continue;

            if (focused) {
                thmDrawAeroPill(48, y - 14, screenWidth - 96, 28, 1);
            }

            // Type tag pill / icon indicator on the left
            {
                const char *tag = "FILE";
                u64 tagFill = GS_SETREG_RGBA(0x46, 0x9E, 0xD8, 0x6E);
                int nameLen = strlen(it->name);

                if (it->isParent) {
                    tag = "UP";
                    tagFill = GS_SETREG_RGBA(0x52, 0xB8, 0xE8, 0x74);
                } else if (it->isDevice) {
                    tag = "DEV";
                    tagFill = GS_SETREG_RGBA(0x14, 0xBA, 0x98, 0x78);
                } else if (it->isDir) {
                    tag = "DIR";
                    tagFill = GS_SETREG_RGBA(0xF0, 0xAC, 0x2C, 0x78);
                } else if (nameLen >= 4 && strcasecmp(it->name + nameLen - 4, ".elf") == 0) {
                    tag = "ELF";
                    tagFill = GS_SETREG_RGBA(0x16, 0xA8, 0xE8, 0x7A);
                } else if (nameLen >= 4 && strcasecmp(it->name + nameLen - 4, ".iso") == 0) {
                    tag = "ISO";
                    tagFill = GS_SETREG_RGBA(0x8E, 0x68, 0xE8, 0x78);
                }

                thmDrawAeroGlassPanel(54, y - 10, 42, 20, 7,
                                      focused ? GS_SETREG_RGBA(0xF0, 0xFC, 0xFF, 0x7C) : tagFill,
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x36);
                fntRenderString(gPS5SmallFont, 75, y, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, tag,
                                focused ? AERO_FONT_RGBA(0x06, 0x4C, 0x8E, 0x80) : AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));
            }

            // Entry name
            {
                char dispName[PS5_FILES_NAME_MAX];
                strncpy(dispName, it->name, sizeof(dispName) - 1);
                dispName[sizeof(dispName) - 1] = '\0';
                fntFitString(focused ? gPS5SemiBoldFont : gPS5RegFont, dispName, screenWidth - 240);
                fntRenderString(focused ? gPS5SemiBoldFont : gPS5RegFont, rowX + 44, y, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, dispName,
                                focused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
            }

            // Right-aligned human-readable file size
            if (!it->isDir && !it->isParent && !it->isDevice) {
                char sizeStr[32];
                if (it->size >= 1073741824ULL)
                    snprintf(sizeStr, sizeof(sizeStr), "%.1f GB", (float)it->size / 1073741824.0f);
                else if (it->size >= 1048576ULL)
                    snprintf(sizeStr, sizeof(sizeStr), "%.1f MB", (float)it->size / 1048576.0f);
                else if (it->size >= 1024ULL)
                    snprintf(sizeStr, sizeof(sizeStr), "%.1f KB", (float)it->size / 1024.0f);
                else
                    snprintf(sizeStr, sizeof(sizeStr), "%u B", (unsigned int)it->size);
                fntRenderString(gPS5SmallFont, screenWidth - 58, y, ALIGN_RIGHT | ALIGN_VCENTER, 0, 0, sizeStr,
                                focused ? AERO_FONT_RGBA(0xE8, 0xFA, 0xFF, 0x80) : AERO_FONT_RGBA(0x16, 0x5C, 0x90, 0x80));
            }
        }

        if (!gPS5FilesBusy && gPS5FilesItemCount <= 0) {
            fntRenderString(gPS5HeaderFont, 320, 250, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "EMPTY FOLDER",
                            AERO_FONT_RGBA(0x0A, 0x42, 0x74, 0x72));
        }

        // Bottom Frosted Aero Footer Dock
        drawAeroFooterBar();
        {
            int nx = thmDrawAeroIconAndText(CROSS_ICON, "Open", gPS5SmallFont, 50, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
            nx = thmDrawAeroIconAndText(TRIANGLE_ICON, "Actions", gPS5SmallFont, nx + 18, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
            thmDrawAeroIconAndText(SQUARE_ICON, "Refresh", gPS5SmallFont, nx + 18, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
            if (gPS5FilesCurrentPath[0] != '\0') {
                thmDrawAeroRightIconAndText(CIRCLE_ICON, "Up", gPS5SmallFont, screenWidth - 50, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
            }
        }

        // Toast notification
        if (gPS5FilesToastFrame && guiFrameId >= (int)gPS5FilesToastFrame && guiFrameId - (int)gPS5FilesToastFrame < 120) {
            int tw = rmUnScaleX(fntCalcDimensions(gPS5SemiBoldFont, gPS5FilesToast)) + 40;
            if (tw < 180) tw = 180;
            if (tw > 420) tw = 420;
            int tx = (screenWidth - tw) / 2;
            int ty = 352;
            thmDrawAeroGlassPanel(tx, ty, tw, 40, 14,
                                  GS_SETREG_RGBA(0x14, 0xB8, 0x96, 0x7A),
                                  GS_SETREG_RGBA(0xE8, 0xFF, 0xF8, 0x80), 0x46);
            fntRenderString(gPS5SemiBoldFont, tx + tw / 2, ty + 20, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, gPS5FilesToast,
                            AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));
        } else if (gPS5FilesToastFrame && guiFrameId - (int)gPS5FilesToastFrame >= 120) {
            gPS5FilesToastFrame = 0;
        }

        // Triangle File Actions Modal
        if (gPS5FilesActionMenuOpen) {
            static const char *fileActions[7] = {
                "Copy", "Cut / Move", "Paste Here", "New Folder", "Rename", "Delete", "Refresh"
            };
            int dlgW = 340;
            int dlgH = 304;
            int dlgX = (screenWidth - dlgW) / 2;
            int dlgY = (screenHeight - dlgH) / 2;
            int a;

            rmDrawRect(0, 0, screenWidth, screenHeight, GS_SETREG_RGBA(0x06, 0x38, 0x64, 0x4C));
            thmDrawAeroGlassPanel(dlgX, dlgY, dlgW, dlgH, 16,
                                  GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x7B),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x3C);
            fntRenderString(gPS5HeaderFont, dlgX + dlgW / 2, dlgY + 26, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "File Actions",
                            AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));

            for (a = 0; a < 7; a++) {
                int ay = dlgY + 64 + a * 34;
                int afoc = (a == gPS5FilesActionSel);
                if (afoc)
                    thmDrawAeroPill(dlgX + 22, ay - 14, dlgW - 44, 28, 1);
                fntRenderString(afoc ? gPS5SemiBoldFont : gPS5RegFont, dlgX + dlgW / 2, ay, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, fileActions[a],
                                afoc ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
            }
        }

        // Delete Confirmation Modal
        if (gPS5FilesConfirmOpen) {
            int dlgW = 440;
            int dlgH = 190;
            int dlgX = (screenWidth - dlgW) / 2;
            int dlgY = (screenHeight - dlgH) / 2;
            int btnY = dlgY + dlgH - 34;
            char confirmMsg[140];

            rmDrawRect(0, 0, screenWidth, screenHeight, GS_SETREG_RGBA(0x06, 0x38, 0x64, 0x52));
            thmDrawAeroGlassPanel(dlgX, dlgY, dlgW, dlgH, 16,
                                  GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x7C),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x3C);
            fntRenderString(gPS5HeaderFont, dlgX + 24, dlgY + 24, ALIGN_LEFT, 0, 0, "Confirm Delete",
                            AERO_FONT_RGBA(0xA8, 0x1E, 0x3A, 0x80));

            if (gPS5FilesSelected >= 0 && gPS5FilesSelected < gPS5FilesItemCount)
                snprintf(confirmMsg, sizeof(confirmMsg), "Delete \"%s\"?", gPS5Files[gPS5FilesSelected].name);
            else
                snprintf(confirmMsg, sizeof(confirmMsg), "Delete selected item?");
            fntFitString(gPS5RegFont, confirmMsg, dlgW - 48);
            fntRenderString(gPS5RegFont, dlgX + 24, dlgY + 76, ALIGN_LEFT, dlgW - 48, 48, confirmMsg,
                            AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));

            {
                int yesX = dlgX + dlgW - 196;
                int noX = dlgX + dlgW - 104;
                thmDrawAeroPill(yesX, btnY - 16, 80, 32, gPS5FilesConfirmFocus);
                fntRenderString(gPS5FilesConfirmFocus ? gPS5SemiBoldFont : gPS5RegFont, yesX + 40, btnY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "Delete",
                                gPS5FilesConfirmFocus ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
                thmDrawAeroPill(noX, btnY - 16, 80, 32, !gPS5FilesConfirmFocus);
                fntRenderString(!gPS5FilesConfirmFocus ? gPS5SemiBoldFont : gPS5RegFont, noX + 40, btnY, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "Cancel",
                                !gPS5FilesConfirmFocus ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80));
            }
        }

        // Busy / Copy / Delete Progress Overlay
        if (gPS5FilesBusy) {
            int dlgW = 420;
            int dlgH = 124;
            int dlgX = (screenWidth - dlgW) / 2;
            int dlgY = (screenHeight - dlgH) / 2;
            char msg[128];

            rmDrawRect(0, 0, screenWidth, screenHeight, GS_SETREG_RGBA(0x06, 0x38, 0x64, 0x42));
            thmDrawAeroGlassPanel(dlgX, dlgY, dlgW, dlgH, 16,
                                  GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x7A),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x3A);
            strncpy(msg, gPS5FilesOpMessage[0] ? gPS5FilesOpMessage : "Working...", sizeof(msg) - 1);
            msg[sizeof(msg) - 1] = '\0';
            fntFitString(gPS5SemiBoldFont, msg, dlgW - 48);
            fntRenderString(gPS5SemiBoldFont, dlgX + dlgW / 2, dlgY + 38, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, msg,
                            AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));

            // Glossy Frutiger Aero progress bar
            {
                int trackX = dlgX + 28;
                int trackY = dlgY + 74;
                int trackW = dlgW - 56;
                int trackH = 14;
                int pct = gPS5FilesOpPercent;
                if (pct < 0) pct = 0;
                if (pct > 100) pct = 100;
                thmDrawAeroGlassPanel(trackX, trackY, trackW, trackH, 7,
                                      GS_SETREG_RGBA(0xC2, 0xE6, 0xF8, 0x78),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x26);
                if (pct > 0) {
                    int barW = (trackW * pct) / 100;
                    if (barW < 10) barW = 10;
                    thmDrawAeroGlassPanel(trackX, trackY, barW, trackH, 7,
                                          GS_SETREG_RGBA(0x14, 0xC6, 0xA8, 0x7C),
                                          GS_SETREG_RGBA(0xEC, 0xFF, 0xFA, 0x80), 0x4E);
                }
            }
            drawPS5DeviceLoadingOverlay();
        }
    } else {
        extern int gPS5SubSel;
        extern int gPS5TempVMode;
        extern int gPS5TempSelectButton;
        extern int gPS5TempUISound;
        extern int gPS5TempShowCoverImages;
        extern int gPS5TempShowGamesLogo;
        extern int gPS5TempSortMode;
        extern int gPS5TempControllerType;
        extern int gPS5SettingsSel;
        extern int gPS5SettingsPage;
        extern int gPS5SmbSettingsSel;
        extern int gPS5ControllerLogVisible;
        extern int gPS5ControllerLogStep;
        extern int gPS5ControllerLogCaptured;
        extern int gPS5ControllerLogNavTestEnabled;
        extern char gPS5ControllerLogDevice[96];
        extern char gPS5ControllerLogLatest[192];
        extern char gPS5ControllerLogPressed[128];
        extern char gPS5ControllerLogBridge[128];
        extern char gPS5ControllerLogRaw[160];
        extern char gPS5ControllerLogDs2[160];
        extern char gPS5ControllerLogStatus[96];
        extern char gPS5ControllerLogLines[20][192];
        extern int gPS5TempEthEnabled;
        extern int gPS5TempSmbAddressType;
        extern int gPS5TempSmbDhcp;
        extern int gPS5TempSmbPort;
        extern int gPS5TempSmbCache;
        extern char gPS5TempSmbIp[16];
        extern char gPS5TempSmbName[17];
        extern char gPS5TempSmbShare[32];
        extern char gPS5TempSmbUser[32];
        extern char gPS5TempSmbPassword[32];
        extern char gPS5TempSmbPrefix[32];
        extern unsigned int gPS5SaveNotifyFrame;
        extern int guiFrameId;

        int rowX = 58;
        int rowY = 82;
        const int rowStep = 42;
        const int cardGap = 14;
        const int cardW = (screenWidth - 68 - cardGap) / 2;
        const int cardH = 108;
        const int listTop = cardH + 34;
        int settingsFocusY = rowY;
        int settingsScrollOffset = 0;

        gPS5BgColorR = 0;
        gPS5BgColorG = 0;
        gPS5BgColorB = 0;

        if (gPS5ControllerLogVisible) {
            const char *steps[] = {
                "IDLE", "DPAD_UP", "DPAD_DOWN", "DPAD_LEFT", "DPAD_RIGHT",
                "A_OR_CROSS", "B_OR_CIRCLE", "X_OR_SQUARE", "Y_OR_TRIANGLE",
                "LB_L1", "RB_R1", "LT_L2", "RT_R2", "VIEW_SELECT",
                "MENU_START", "L3", "R3", "LEFT_STICK_MOVE", "RIGHT_STICK_MOVE", NULL};
            int panelX = 34;
            int panelY = 74;
            int panelW = screenWidth - 68;
            int panelH = screenHeight - 148;
            int footerY = screenHeight - 47;
            char stepText[96];
            char capturedText[64];
            char latestLine[192];
            char pressedLine[128];
            char bridgeLine[128];
            char rawLine[160];
            char ds2Line[160];
            char navLine[64];

            strncpy(latestLine, gPS5ControllerLogLatest, sizeof(latestLine) - 1);
            latestLine[sizeof(latestLine) - 1] = '\0';
            fntFitString(gPS5SmallFont, latestLine, panelW - 44);
            strncpy(pressedLine, gPS5ControllerLogPressed, sizeof(pressedLine) - 1);
            pressedLine[sizeof(pressedLine) - 1] = '\0';
            fntFitString(gPS5SmallFont, pressedLine, panelW - 44);
            strncpy(bridgeLine, gPS5ControllerLogBridge, sizeof(bridgeLine) - 1);
            bridgeLine[sizeof(bridgeLine) - 1] = '\0';
            fntFitString(gPS5SmallFont, bridgeLine, panelW - 44);
            strncpy(rawLine, gPS5ControllerLogRaw, sizeof(rawLine) - 1);
            rawLine[sizeof(rawLine) - 1] = '\0';
            fntFitString(gPS5SmallFont, rawLine, panelW - 44);
            strncpy(ds2Line, gPS5ControllerLogDs2, sizeof(ds2Line) - 1);
            ds2Line[sizeof(ds2Line) - 1] = '\0';
            fntFitString(gPS5SmallFont, ds2Line, panelW - 44);

            thmDrawAeroBackground();
            thmDrawAeroGlassPanel(34, 22, screenWidth - 68, 42, 14,
                                  GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x6E),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x36);
            fntRenderString(gPS5HeaderFont, 54, 43, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "Controller Log", AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));

            thmDrawAeroGlassPanel(panelX, panelY, panelW, panelH, 16,
                                  GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x76),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7E), 0x30);

            snprintf(stepText, sizeof(stepText), "Step %d: %s", gPS5ControllerLogStep + 1, steps[gPS5ControllerLogStep] ? steps[gPS5ControllerLogStep] : "DONE");
            snprintf(capturedText, sizeof(capturedText), "Captured: %d", gPS5ControllerLogCaptured);
            snprintf(navLine, sizeof(navLine), "Nav Test: %s", gPS5ControllerLogNavTestEnabled ? "ON" : "OFF");

            fntRenderString(gPS5SemiBoldFont, panelX + 20, panelY + 18, ALIGN_LEFT, 0, 0, stepText, AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));
            fntRenderString(gPS5SmallFont, panelX + panelW - 20, panelY + 20, ALIGN_RIGHT, 0, 0, capturedText, AERO_FONT_RGBA(0x14, 0x5A, 0x8A, 0x80));
            fntRenderString(gPS5SmallFont, panelX + panelW - 20, panelY + 46, ALIGN_RIGHT, 0, 0, navLine,
                            gPS5ControllerLogNavTestEnabled ? AERO_FONT_RGBA(0x0E, 0x7E, 0x58, 0x80) : AERO_FONT_RGBA(0x36, 0x62, 0x84, 0x80));
            fntRenderString(gPS5SmallFont, panelX + 20, panelY + 60, ALIGN_LEFT, 0, 0, gPS5ControllerLogDevice, AERO_FONT_RGBA(0x0B, 0x42, 0x72, 0x80));
            fntRenderString(gPS5SmallFont, panelX + 20, panelY + 86, ALIGN_LEFT, 0, 0, pressedLine, AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));
            fntRenderString(gPS5SmallFont, panelX + 20, panelY + 112, ALIGN_LEFT, 0, 0, bridgeLine, AERO_FONT_RGBA(0x0A, 0x5A, 0x9C, 0x80));
            fntRenderString(gPS5SmallFont, panelX + 20, panelY + 138, ALIGN_LEFT, 0, 0, rawLine, AERO_FONT_RGBA(0x0D, 0x6E, 0x52, 0x80));
            fntRenderString(gPS5SmallFont, panelX + 20, panelY + 164, ALIGN_LEFT, 0, 0, ds2Line, AERO_FONT_RGBA(0x8C, 0x4E, 0x0A, 0x80));
            fntRenderString(gPS5SmallFont, panelX + 20, panelY + 190, ALIGN_LEFT, 0, 0, latestLine, AERO_FONT_RGBA(0x28, 0x56, 0x7A, 0x80));
            fntRenderString(gPS5SmallFont, panelX + 20, panelY + 216, ALIGN_LEFT, 0, 0, "Leave controller idle and report Raw + DS2 if drift appears.", AERO_FONT_RGBA(0x16, 0x50, 0x7C, 0x80));
            fntRenderString(gPS5SmallFont, panelX + 20, panelY + 242, ALIGN_LEFT, 0, 0, gPS5ControllerLogStatus, AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));

            if (gPS5ControllerLogLines[gPS5ControllerLogStep][0]) {
                char savedLine[192];
                strncpy(savedLine, gPS5ControllerLogLines[gPS5ControllerLogStep], sizeof(savedLine) - 1);
                savedLine[sizeof(savedLine) - 1] = '\0';
                fntFitString(gPS5SmallFont, savedLine, panelW - 44);
                fntRenderString(gPS5SmallFont, panelX + 20, panelY + 270, ALIGN_LEFT, 0, 0, savedLine, AERO_FONT_RGBA(0x24, 0x56, 0x7C, 0x80));
            }

            drawAeroFooterBar();
            {
                int nx = thmDrawAeroIconAndText(CROSS_ICON, "Capture", gPS5SmallFont, 50, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
                nx = thmDrawAeroIconAndText(SQUARE_ICON, "Save", gPS5SmallFont, nx + 20, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
                thmDrawAeroIconAndText(TRIANGLE_ICON, "Nav Test", gPS5SmallFont, nx + 20, footerY,
                                       gPS5ControllerLogNavTestEnabled ? AERO_FONT_RGBA(0x0C, 0x78, 0x50, 0x80) : AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
                thmDrawAeroRightIconAndText(CIRCLE_ICON, "Close", gPS5SmallFont, screenWidth - 50, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
            }
            return;
        }

        if (gPS5SettingsPage == 1) {
            int listTopY = 76;
            int listBottomY = 402;
            int smbRowY = 104;
            int smbRowStep = 40;
            int smbFocusY = smbRowY + gPS5SmbSettingsSel * smbRowStep;
            int smbScrollOffset = 0;
            int rightX = screenWidth - 58;
            int footerY = screenHeight - 47;
            int i;

            if (smbFocusY > listBottomY - 36)
                smbScrollOffset = smbFocusY - (listBottomY - 36);
            else if (smbFocusY < listTopY + 30)
                smbScrollOffset = smbFocusY - (listTopY + 30);
            smbRowY -= smbScrollOffset;

            thmDrawAeroBackground();
            thmDrawAeroGlassPanel(34, 22, screenWidth - 68, 44, 14,
                                  GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x6E),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x38);
            fntRenderString(gPS5HeaderFont, 54, 44, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "SMB Settings", AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));

            thmDrawAeroGlassPanel(34, listTopY, screenWidth - 68, listBottomY - listTopY, 16,
                                  GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x68),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x30);

            for (i = 0; i < PS5_SMB_SETTINGS_COUNT; i++) {
                char value[96];
                const char *label = "";
                int y = smbRowY + i * smbRowStep;
                int focused = gPS5SmbSettingsSel == i;

                if (y < listTopY + 20 || y > listBottomY - 22)
                    continue;

                switch (i) {
                    case 0:
                        label = "SMB games";
                        snprintf(value, sizeof(value), "< %s >", gPS5TempEthEnabled ? "On" : "Off");
                        break;
                    case 1:
                        label = "Server IP";
                        snprintf(value, sizeof(value), "%s", gPS5TempSmbIp[0] ? gPS5TempSmbIp : "Not set");
                        break;
                    case 2:
                        label = "Share name";
                        snprintf(value, sizeof(value), "%s", gPS5TempSmbShare[0] ? gPS5TempSmbShare : "Not set");
                        break;
                    case 3:
                        label = "Username";
                        snprintf(value, sizeof(value), "%s", gPS5TempSmbUser[0] ? gPS5TempSmbUser : "Guest");
                        break;
                    case 4:
                        label = "Password";
                        snprintf(value, sizeof(value), "%s", gPS5TempSmbPassword[0] ? "********" : "None");
                        break;
                    case 5:
                        label = "Address type";
                        snprintf(value, sizeof(value), "< %s >", gPS5TempSmbAddressType ? "NetBIOS" : "IP");
                        break;
                    case 6:
                        label = "Server name";
                        snprintf(value, sizeof(value), "%s", gPS5TempSmbName[0] ? gPS5TempSmbName : "Not set");
                        break;
                    case 7:
                        label = "PS2 DHCP";
                        snprintf(value, sizeof(value), "< %s >", gPS5TempSmbDhcp ? "On" : "Off");
                        break;
                    case 8:
                        label = "Port";
                        snprintf(value, sizeof(value), "%d", gPS5TempSmbPort);
                        break;
                    case 9:
                        label = "Prefix";
                        snprintf(value, sizeof(value), "%s", gPS5TempSmbPrefix[0] ? gPS5TempSmbPrefix : "None");
                        break;
                    case 10:
                        label = "SMB cache";
                        snprintf(value, sizeof(value), "%d", gPS5TempSmbCache);
                        break;
                }

                fntFitString(focused ? gPS5SemiBoldFont : gPS5RegFont, value, 260);
                if (focused) {
                    thmDrawAeroPill(48, y - 16, screenWidth - 96, 32, 1);
                }
                fntRenderString(focused ? gPS5SemiBoldFont : gPS5RegFont, rowX, y, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, label,
                                focused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0B, 0x3B, 0x6A, 0x80));
                fntRenderString(focused ? gPS5SemiBoldFont : gPS5RegFont, rightX, y, ALIGN_RIGHT | ALIGN_VCENTER, 0, 0, value,
                                focused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x10, 0x64, 0x9E, 0x80));
            }

            drawAeroFooterBar();
            {
                int isToggle = (gPS5SmbSettingsSel == 0 || gPS5SmbSettingsSel == 5 || gPS5SmbSettingsSel == 7);
                u64 modifyColor = isToggle ? AERO_FONT_RGBA(0x52, 0x7A, 0x9C, 0x58) : AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80);
                thmDrawAeroIconAndText(CROSS_ICON, "Modify", gPS5SmallFont, 50, footerY, modifyColor, isToggle ? 0x48 : 0x80);

                int nextRightX = thmDrawAeroRightIconAndText(CIRCLE_ICON, "Back", gPS5SmallFont, screenWidth - 50, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
                int saveLeftX = thmDrawAeroRightIconAndText(SQUARE_ICON, "Save", gPS5SmallFont, nextRightX - 18, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
                thmDrawAeroRightIconAndText(TRIANGLE_ICON, "Check", gPS5SmallFont, saveLeftX - 18, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
            }

            if (gPS5SaveNotifyFrame && guiFrameId >= (int)gPS5SaveNotifyFrame && guiFrameId - (int)gPS5SaveNotifyFrame < 120) {
                int toastW = 224;
                int toastH = 42;
                int toastX = (screenWidth - toastW) / 2;
                int toastY = 358;
                thmDrawAeroGlassPanel(toastX, toastY, toastW, toastH, 14,
                                      GS_SETREG_RGBA(0x14, 0xB8, 0x96, 0x7A),
                                      GS_SETREG_RGBA(0xE8, 0xFF, 0xF8, 0x80), 0x46);
                fntRenderString(gPS5SemiBoldFont, toastX + toastW / 2, toastY + toastH / 2, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "Save Successful",
                                AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));
            } else if (gPS5SaveNotifyFrame && guiFrameId - (int)gPS5SaveNotifyFrame >= 120) {
                gPS5SaveNotifyFrame = 0;
            }

            drawPS5SaveBusyOverlay();
            drawPS5SmbDialogOverlay();
            drawPS5SmbCheckDialogOverlay();
            return;
        } else if (gPS5SettingsPage == 2) {
            int listTopY = 76;
            int listBottomY = 402;
            int advRowY = 104;
            int advRowStep = 38;
            int advFocusY = advRowY + gPS5AdvSettingsSel * advRowStep;
            int advScrollOffset = 0;
            int rightX = screenWidth - 58;
            int footerY = screenHeight - 47;
            static const char *startModes[3] = {"Off", "Manual", "Auto"};
            int i;

            if (advFocusY > listBottomY - 34)
                advScrollOffset = advFocusY - (listBottomY - 34);
            else if (advFocusY < listTopY + 28)
                advScrollOffset = advFocusY - (listTopY + 28);
            advRowY -= advScrollOffset;

            thmDrawAeroBackground();
            thmDrawAeroGlassPanel(34, 22, screenWidth - 68, 44, 14,
                                  GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x6E),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x38);
            fntRenderString(gPS5HeaderFont, 54, 44, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "Advanced Settings",
                            AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));
            fntRenderString(gPS5SmallFont, screenWidth - 54, 44, ALIGN_RIGHT | ALIGN_VCENTER, 0, 0, "PS2 Loader",
                            AERO_FONT_RGBA(0x0E, 0x62, 0x9C, 0x80));

            thmDrawAeroGlassPanel(34, listTopY, screenWidth - 68, listBottomY - listTopY, 16,
                                  GS_SETREG_RGBA(0xE8, 0xF9, 0xFF, 0x68),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x30);

            for (i = 0; i < 14; i++) {
                char value[96];
                const char *label = "";
                int y = advRowY + i * advRowStep;
                int focused = (gPS5AdvSettingsSel == i);

                if (y < listTopY + 18 || y > listBottomY - 20)
                    continue;

                switch (i) {
                    case 0:
                        label = "Aspect Ratio";
                        snprintf(value, sizeof(value), "< %s >", gWideScreen ? "16:9 Widescreen" : "4:3 Standard");
                        break;
                    case 1:
                        label = "TV Overscan";
                        snprintf(value, sizeof(value), "< %d >", gOverscan);
                        break;
                    case 2:
                        label = "Display X Offset";
                        snprintf(value, sizeof(value), "< %d >", gXOff);
                        break;
                    case 3:
                        label = "Display Y Offset";
                        snprintf(value, sizeof(value), "< %d >", gYOff);
                        break;
                    case 4:
                        label = "IGR / Exit Path";
                        snprintf(value, sizeof(value), "%s", gExitPath[0] ? gExitPath : "Browser");
                        break;
                    case 5:
                        label = "Write Operations";
                        snprintf(value, sizeof(value), "< %s >", gEnableWrite ? "On" : "Off");
                        break;
                    case 6:
                        label = "Remember Last Game";
                        snprintf(value, sizeof(value), "< %s >", gRememberLastPlayed ? "On" : "Off");
                        break;
                    case 7:
                        label = "USB / BDM Mode";
                        snprintf(value, sizeof(value), "< %s >", startModes[(gBDMStartMode >= 0 && gBDMStartMode < 3) ? gBDMStartMode : 0]);
                        break;
                    case 8:
                        label = "MX4SIO Support";
                        snprintf(value, sizeof(value), "< %s >", gEnableMX4SIO ? "On" : "Off");
                        break;
                    case 9:
                        label = "Internal HDD (APA)";
                        snprintf(value, sizeof(value), "< %s >", startModes[(gHDDStartMode >= 0 && gHDDStartMode < 3) ? gHDDStartMode : 0]);
                        break;
                    case 10:
                        label = "Internal HDD (exFAT)";
                        snprintf(value, sizeof(value), "< %s >", gEnableBdmHDD ? "On" : "Off");
                        break;
                    case 11:
                        label = "Menu Music (BGM)";
                        snprintf(value, sizeof(value), "< %s >", gEnableBGM ? "On" : "Off");
                        break;
                    case 12:
                        label = "Exit PS2 Loader";
                        snprintf(value, sizeof(value), "Exit >");
                        break;
                    case 13:
                        label = "Power Off PS2";
                        snprintf(value, sizeof(value), "Shutdown >");
                        break;
                }

                fntFitString(focused ? gPS5SemiBoldFont : gPS5RegFont, value, 240);
                if (focused)
                    thmDrawAeroPill(48, y - 15, screenWidth - 96, 30, 1);
                fntRenderString(focused ? gPS5SemiBoldFont : gPS5RegFont, rowX, y, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, label,
                                focused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x0B, 0x3B, 0x6A, 0x80));
                fntRenderString(focused ? gPS5SemiBoldFont : gPS5RegFont, rightX, y, ALIGN_RIGHT | ALIGN_VCENTER, 0, 0, value,
                                focused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x10, 0x64, 0x9E, 0x80));
            }

            drawAeroFooterBar();
            {
                thmDrawAeroIconAndText(CROSS_ICON, "Modify", gPS5SmallFont, 50, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
                int nextRightX = thmDrawAeroRightIconAndText(CIRCLE_ICON, "Back", gPS5SmallFont, screenWidth - 50, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
                thmDrawAeroRightIconAndText(SQUARE_ICON, "Save", gPS5SmallFont, nextRightX - 20, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
            }

            if (gPS5SaveNotifyFrame && guiFrameId >= (int)gPS5SaveNotifyFrame && guiFrameId - (int)gPS5SaveNotifyFrame < 120) {
                int toastW = 224;
                int toastH = 42;
                int toastX = (screenWidth - toastW) / 2;
                int toastY = 358;
                thmDrawAeroGlassPanel(toastX, toastY, toastW, toastH, 14,
                                      GS_SETREG_RGBA(0x14, 0xB8, 0x96, 0x7A),
                                      GS_SETREG_RGBA(0xE8, 0xFF, 0xF8, 0x80), 0x46);
                fntRenderString(gPS5SemiBoldFont, toastX + toastW / 2, toastY + toastH / 2, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "Save Successful",
                                AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));
            } else if (gPS5SaveNotifyFrame && guiFrameId - (int)gPS5SaveNotifyFrame >= 120) {
                gPS5SaveNotifyFrame = 0;
            }

            drawPS5SaveBusyOverlay();
            return;
        }

        // Main Settings Tab (Frutiger Aero 4:3 Layout)
        thmDrawAeroBackground();

        if (gPS5SubSel == 7 || gPS5SubSel == 8)
            settingsFocusY = rowY + (cardH / 2);
        else if (gPS5SubSel == 10)
            settingsFocusY = rowY + listTop;
        else if (gPS5SubSel == 11)
            settingsFocusY = rowY + listTop + rowStep;
        else if (gPS5SubSel == 9)
            settingsFocusY = rowY + listTop + (9 * rowStep);
        else
            settingsFocusY = rowY + listTop + ((gPS5SubSel + 2) * rowStep);

        if (settingsFocusY > 362)
            settingsScrollOffset = settingsFocusY - 362;
        else if (settingsFocusY < 96)
            settingsScrollOffset = settingsFocusY - 96;
        rowY -= settingsScrollOffset;

        // 1. Settings list rows (clipped cleanly between top nav and footer)
        {
            const char *resText = "Standard";
            const char *ssNames[4] = {"Off", "1 Min", "2 Min", "5 Min"};
            char themeStr[64];
            char ssStr[64];
            char valStr[64];
            char selectButtonStr[64];
            char uiSoundStr[64];
            char showCoverStr[64];
            char showLogoStr[64];
            char sortStr[96];
            char controllerStr[96];
            const char *controllerText = "PS2 DualShock 2";
            int rightX = screenWidth - 58;
            int ssIdx = gPS5Screensaver >= 0 && gPS5Screensaver <= 3 ? gPS5Screensaver : 2;

            snprintf(themeStr, sizeof(themeStr), "< %s >", thmGetAeroPaletteName(gPS5AeroPalette));
            drawPS5SettingsRow(rowX, rightX, rowY + listTop, "Color Theme", themeStr, gPS5SubSel == 10);

            snprintf(ssStr, sizeof(ssStr), "< %s >  (X: Preview)", ssNames[ssIdx]);
            drawPS5SettingsRow(rowX, rightX, rowY + listTop + rowStep, "Bubble Screensaver", ssStr, gPS5SubSel == 11);

            if (gPS5TempVMode == 3) resText = "Progressive 480p";
            else if (gPS5TempVMode == 10) resText = "720p";
            else if (gPS5TempVMode == 11) resText = "1080i";
            snprintf(valStr, sizeof(valStr), "< %s >", resText);
            drawPS5SettingsRow(rowX, rightX, rowY + listTop + (rowStep * 2), "Resolution", valStr, gPS5SubSel == 0);

            snprintf(selectButtonStr, sizeof(selectButtonStr), "< %s >", gPS5TempSelectButton == KEY_CROSS ? "Cross" : "Circle");
            drawPS5SettingsRow(rowX, rightX, rowY + listTop + (rowStep * 3), "Select button", selectButtonStr, gPS5SubSel == 1);

            snprintf(uiSoundStr, sizeof(uiSoundStr), "< %s >", gPS5TempUISound ? "On" : "Off");
            drawPS5SettingsRow(rowX, rightX, rowY + listTop + (rowStep * 4), "UI Sound", uiSoundStr, gPS5SubSel == 2);

            snprintf(showCoverStr, sizeof(showCoverStr), "< %s >", gPS5TempShowCoverImages ? "On" : "Off");
            drawPS5SettingsRow(rowX, rightX, rowY + listTop + (rowStep * 5), "Show cover images", showCoverStr, gPS5SubSel == 3);

            snprintf(showLogoStr, sizeof(showLogoStr), "< %s >", gPS5TempShowGamesLogo ? "On" : "Off");
            drawPS5SettingsRow(rowX, rightX, rowY + listTop + (rowStep * 6), "Show games logo", showLogoStr, gPS5SubSel == 4);

            snprintf(sortStr, sizeof(sortStr), "< %s >", gPS5TempSortMode ? "Available games" : "Each letter");
            drawPS5SettingsRow(rowX, rightX, rowY + listTop + (rowStep * 7), "Sorting games", sortStr, gPS5SubSel == 5);

            if (gPS5TempControllerType == 1)
                controllerText = "PS3/PS4 USB";
            else if (gPS5TempControllerType == 2)
                controllerText = "PS3/PS4 Bluetooth";
            else if (gPS5TempControllerType == 3)
                controllerText = "Xbox / XInput USB";
            snprintf(controllerStr, sizeof(controllerStr), "< %s >", controllerText);
            drawPS5SettingsRow(rowX, rightX, rowY + listTop + (rowStep * 8), "Controller", controllerStr, gPS5SubSel == 6);

            drawPS5SettingsRow(rowX, rightX, rowY + listTop + (rowStep * 9), "Advanced Settings", "Configure >", gPS5SubSel == 9);
        }

        // 2. Quick action Frutiger Aero crystal cards (only draw when visible below top bar)
        if (rowY + cardH > 72 && rowY < 406) {
            char coverSummary[96];
            char smbSummary[96];
            char coverButton[32];
            int coverFocused = gPS5SubSel == 7;
            int smbFocused = gPS5SubSel == 8;
            int cardX = 34;
            int smbCardX = cardX + cardW + cardGap;
            int cardY = rowY;
            int cardRadius = 15;

            snprintf(coverSummary, sizeof(coverSummary), "Download missing game covers");
            snprintf(smbSummary, sizeof(smbSummary), "Network shared SMB games");
            if (gPS5CoverDownloadStatus == PS5_COVER_DOWNLOAD_WIP)
                snprintf(coverButton, sizeof(coverButton), "Downloading");
            else
                snprintf(coverButton, sizeof(coverButton), "Download");

            // Card 1: Game Covers
            if (coverFocused) {
                thmDrawAeroGlow(cardX + cardW / 2, cardY + cardH / 2, cardW + 34, cardH + 28, GS_SETREG_RGBA(0x64, 0xEE, 0xFF, 0x3E));
                thmDrawAeroGlassPanel(cardX, cardY, cardW, cardH, cardRadius,
                                      GS_SETREG_RGBA(0x0C, 0x94, 0xEC, 0x76),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x4A);
            } else {
                thmDrawAeroGlassPanel(cardX, cardY, cardW, cardH, cardRadius,
                                      GS_SETREG_RGBA(0xEA, 0xFA, 0xFF, 0x6E),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x36);
            }
            fntRenderString(gPS5SemiBoldFont, cardX + 16, cardY + 14, ALIGN_LEFT, 0, 0, "Game Covers",
                            coverFocused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));
            fntFitString(gPS5SmallFont, coverSummary, cardW - 32);
            fntRenderString(gPS5SmallFont, cardX + 16, cardY + 38, ALIGN_LEFT, 0, 0, coverSummary,
                            coverFocused ? AERO_FONT_RGBA(0xE2, 0xF8, 0xFF, 0x80) : AERO_FONT_RGBA(0x16, 0x56, 0x84, 0x80));
            {
                int btnW = (gPS5CoverDownloadStatus == PS5_COVER_DOWNLOAD_WIP) ? 124 : 104;
                int btnH = 28;
                int btnX = cardX + 16;
                int btnY = cardY + 68;
                thmDrawAeroGlassPanel(btnX, btnY, btnW, btnH, 11,
                                      coverFocused ? GS_SETREG_RGBA(0xF0, 0xFC, 0xFF, 0x7C) : GS_SETREG_RGBA(0x14, 0x9A, 0xE8, 0x74),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x44);
                fntRenderString(gPS5SmallFont, btnX + (btnW / 2), btnY + (btnH / 2), ALIGN_CENTER | ALIGN_VCENTER, 0, 0, coverButton,
                                coverFocused ? AERO_FONT_RGBA(0x08, 0x4C, 0x8C, 0x80) : AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));
            }

            // Card 2: SMB Settings
            if (smbFocused) {
                thmDrawAeroGlow(smbCardX + cardW / 2, cardY + cardH / 2, cardW + 34, cardH + 28, GS_SETREG_RGBA(0x64, 0xEE, 0xFF, 0x3E));
                thmDrawAeroGlassPanel(smbCardX, cardY, cardW, cardH, cardRadius,
                                      GS_SETREG_RGBA(0x0C, 0x94, 0xEC, 0x76),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x4A);
            } else {
                thmDrawAeroGlassPanel(smbCardX, cardY, cardW, cardH, cardRadius,
                                      GS_SETREG_RGBA(0xEA, 0xFA, 0xFF, 0x6E),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x36);
            }
            fntRenderString(gPS5SemiBoldFont, smbCardX + 16, cardY + 14, ALIGN_LEFT, 0, 0, "SMB Settings",
                            smbFocused ? AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80) : AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));
            fntFitString(gPS5SmallFont, smbSummary, cardW - 32);
            fntRenderString(gPS5SmallFont, smbCardX + 16, cardY + 38, ALIGN_LEFT, 0, 0, smbSummary,
                            smbFocused ? AERO_FONT_RGBA(0xE2, 0xF8, 0xFF, 0x80) : AERO_FONT_RGBA(0x16, 0x56, 0x84, 0x80));
            {
                const char *smbState = gPS5TempEthEnabled ? "On" : "Off";
                int smbBtnW = 86;
                int smbBtnH = 28;
                int smbBtnX = smbCardX + 16;
                int smbBtnY = cardY + 68;
                u64 smbBtnFill = gPS5TempEthEnabled
                    ? GS_SETREG_RGBA(0x18, 0xC4, 0x98, 0x78)
                    : (smbFocused ? GS_SETREG_RGBA(0xF0, 0xFC, 0xFF, 0x7C) : GS_SETREG_RGBA(0x14, 0x9A, 0xE8, 0x74));
                u64 smbBtnText = (!gPS5TempEthEnabled && smbFocused)
                    ? AERO_FONT_RGBA(0x08, 0x4C, 0x8C, 0x80)
                    : AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80);
                thmDrawAeroGlassPanel(smbBtnX, smbBtnY, smbBtnW, smbBtnH, 11, smbBtnFill, GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x44);
                fntRenderString(gPS5SmallFont, smbBtnX + (smbBtnW / 2), smbBtnY + (smbBtnH / 2), ALIGN_CENTER | ALIGN_VCENTER, 0, 0, smbState, smbBtnText);
            }
        }

        // Top Navigation Bar & Footer Bar drawn on top of scrolled list
        drawAeroTopNavBar(1, NULL);
        drawAeroFooterBar();

        // Creator tag + Footer action helpers
        {
            extern GSTEXTURE gPS5InstagramTex;
            extern int gPS5InstagramTexLoaded;
            extern void *Instagram_icon_png;
            int footerY = screenHeight - 47;

            if (!gPS5InstagramTexLoaded) {
                memset(&gPS5InstagramTex, 0, sizeof(GSTEXTURE));
                if (texLoadMem(&gPS5InstagramTex, &Instagram_icon_png) >= 0) {
                    gPS5InstagramTexLoaded = 1;
                } else {
                    LOG("Failed to load Instagram icon from memory\n");
                }
            }

            int textStartX = 52;
            if (gPS5InstagramTexLoaded) {
                rmDrawPixmap(&gPS5InstagramTex, 52, footerY, ALIGN_LEFT | ALIGN_VCENTER, 18, 18, 1, gDefaultCol);
                textStartX = 52 + 24;
            }

            fntRenderString(gPS5SmallFont, textStartX, footerY, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "irfanmatheena", AERO_FONT_RGBA(0x0C, 0x46, 0x7A, 0x80));

            int saveGroupX = thmDrawAeroRightIconAndText(SQUARE_ICON, "Save", gPS5SemiBoldFont, screenWidth - 52, footerY, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);

            if (gPS5SubSel == 0) {
                int changed = (gVMode != gPS5TempVMode);
                u64 applyColor = changed ? AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80) : AERO_FONT_RGBA(0x52, 0x7A, 0x9C, 0x58);
                thmDrawAeroRightIconAndText(CROSS_ICON, "Apply", gPS5SemiBoldFont, saveGroupX - 24, footerY, applyColor, changed ? 0x80 : 0x48);
            }
        }

        if (gPS5SaveNotifyFrame && guiFrameId >= (int)gPS5SaveNotifyFrame && guiFrameId - (int)gPS5SaveNotifyFrame < 120) {
            int toastW = 224;
            int toastH = 42;
            int toastX = (screenWidth - toastW) / 2;
            int toastY = 358;
            thmDrawAeroGlassPanel(toastX, toastY, toastW, toastH, 14,
                                  GS_SETREG_RGBA(0x14, 0xB8, 0x96, 0x7A),
                                  GS_SETREG_RGBA(0xE8, 0xFF, 0xF8, 0x80), 0x46);
            fntRenderString(gPS5SemiBoldFont, toastX + toastW / 2, toastY + toastH / 2, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "Save Successful",
                            AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80));
        } else if (gPS5SaveNotifyFrame && guiFrameId - (int)gPS5SaveNotifyFrame >= 120) {
            gPS5SaveNotifyFrame = 0;
        }

        drawPS5SaveBusyOverlay();

        // Draw cover download progress dialog if active
        extern int gPS5CoverDownloadStatus;
        if (gPS5CoverDownloadStatus != PS5_COVER_DOWNLOAD_IDLE) {
            extern int gPS5CoverDownloadPercent;
            extern int gPS5CoverDownloadCurrent;
            extern int gPS5CoverDownloadTotal;
            extern int gPS5CoverDownloadMode;
            extern char gPS5CoverDownloadTitle[96];
            extern char gPS5CoverDownloadUrl[768];

            int dlgW = 472;
            int dlgH = 278;
            int dlgX = (screenWidth - dlgW) / 2;
            int dlgY = (screenHeight - dlgH) / 2;

            rmDrawRect(0, 0, screenWidth, screenHeight, GS_SETREG_RGBA(0x06, 0x38, 0x64, 0x4C));
            thmDrawAeroGlassPanel(dlgX, dlgY, dlgW, dlgH, 16,
                                  GS_SETREG_RGBA(0xEC, 0xFA, 0xFF, 0x7A),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x3C);

            fntRenderString(gPS5HeaderFont, dlgX + 24, dlgY + 22, ALIGN_LEFT, 0, 0, "Download Covers", AERO_FONT_RGBA(0x06, 0x32, 0x5E, 0x80));

            if (gPS5CoverDownloadStatus == PS5_COVER_DOWNLOAD_PROMPT) {
                int listX = dlgX + 42;
                int firstY = dlgY + 106;
                int promptStep = 44;
                int missingFocused = gPS5CoverDownloadMode == PS5_COVER_DOWNLOAD_MISSING;
                u64 focusedColor = AERO_FONT_RGBA(0xFF, 0xFF, 0xFF, 0x80);
                u64 idleColor = AERO_FONT_RGBA(0x0B, 0x3C, 0x6B, 0x80);

                thmDrawAeroPill(dlgX + 24, firstY - 17, dlgW - 48, 34, !missingFocused);
                fntRenderString(!missingFocused ? gPS5SemiBoldFont : gPS5RegFont, listX, firstY, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "Full games",
                                !missingFocused ? focusedColor : idleColor);

                thmDrawAeroPill(dlgX + 24, firstY + promptStep - 17, dlgW - 48, 34, missingFocused);
                fntRenderString(missingFocused ? gPS5SemiBoldFont : gPS5RegFont, listX, firstY + promptStep, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "Missing games",
                                missingFocused ? focusedColor : idleColor);

                int cancelX = thmDrawAeroRightIconAndText(CIRCLE_ICON, "Cancel", gPS5SemiBoldFont, dlgX + dlgW - 24, dlgY + dlgH - 32, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
                thmDrawAeroRightIconAndText(CROSS_ICON, "Start", gPS5SemiBoldFont, cancelX - 24, dlgY + dlgH - 32, AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80), 0x80);
                return;
            }

            fntRenderString(gPS5SemiBoldFont, dlgX + 24, dlgY + 60, ALIGN_LEFT, dlgW - 48, 28, gPS5CoverDownloadTitle, AERO_FONT_RGBA(0x0A, 0x48, 0x82, 0x80));

            {
                char statusText[768];
                char line[160];
                char *lineStart;
                char *lineEnd;
                int lineIndex = 0;
                int lineY = dlgY + 90;

                strncpy(statusText, gPS5CoverDownloadUrl, sizeof(statusText) - 1);
                statusText[sizeof(statusText) - 1] = '\0';
                lineStart = statusText;

                while (lineStart && *lineStart && lineIndex < 5) {
                    lineEnd = strchr(lineStart, '\n');
                    if (lineEnd)
                        *lineEnd = '\0';

                    strncpy(line, lineStart, sizeof(line) - 1);
                    line[sizeof(line) - 1] = '\0';
                    fntFitString(gPS5SmallFont, line, dlgW - 48);
                    fntRenderString(gPS5SmallFont, dlgX + 24, lineY + lineIndex * 20, ALIGN_LEFT, 0, 0, line, AERO_FONT_RGBA(0x1C, 0x52, 0x7A, 0x80));

                    if (!lineEnd)
                        break;
                    lineStart = lineEnd + 1;
                    lineIndex++;
                }
            }

            // Glossy Frutiger Aero Progress Bar
            {
                int trackX = dlgX + 24;
                int trackY = dlgY + 210;
                int trackW = dlgW - 48;
                int trackH = 12;
                thmDrawAeroGlassPanel(trackX, trackY, trackW, trackH, 6,
                                      GS_SETREG_RGBA(0xC2, 0xE6, 0xF8, 0x78),
                                      GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x7C), 0x26);
                int barW = (trackW * gPS5CoverDownloadPercent) / 100;
                if (barW > trackW) barW = trackW;
                if (barW > 4) {
                    thmDrawAeroGlassPanel(trackX, trackY, barW, trackH, 6,
                                          GS_SETREG_RGBA(0x14, 0xC6, 0xA8, 0x7C),
                                          GS_SETREG_RGBA(0xEC, 0xFF, 0xFA, 0x80), 0x4E);
                }
            }

            char progressText[64];
            if (gPS5CoverDownloadStatus == PS5_COVER_DOWNLOAD_WIP) {
                snprintf(progressText, sizeof(progressText), "%d/%d Games  %d%%", gPS5CoverDownloadCurrent, gPS5CoverDownloadTotal, gPS5CoverDownloadPercent);
            } else {
                snprintf(progressText, sizeof(progressText), "%d%%", gPS5CoverDownloadPercent);
            }
            fntRenderString(gPS5SmallFont, dlgX + dlgW - 24, dlgY + 190, ALIGN_RIGHT, 0, 0, progressText, AERO_FONT_RGBA(0x0B, 0x4A, 0x7C, 0x80));

            {
                int btnY = dlgY + dlgH - 32;
                int btnRight = dlgX + dlgW - 24;
                u64 btnColor = AERO_FONT_RGBA(0x08, 0x34, 0x62, 0x80);
                if (gPS5CoverDownloadStatus == PS5_COVER_DOWNLOAD_WIP) {
                    thmDrawAeroRightIconAndText(CIRCLE_ICON, "Cancel", gPS5SemiBoldFont, btnRight, btnY, btnColor, 0x80);
                } else {
                    thmDrawAeroRightIconAndText(CIRCLE_ICON, "Close", gPS5SemiBoldFont, btnRight, btnY, btnColor, 0x80);
                }
            }
        }

        drawPS5SmbDialogOverlay();
        drawPS5SmbCheckDialogOverlay();
    }
}

static void drawItemsList(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    if (gPS5Mode) {
        drawPS5Launcher(menu, item, elem);
        return;
    }

    if (item) {

        items_list_t *itemsList = (items_list_t *)elem->extended;

        int posX = elem->posX, posY = elem->posY;
        if (elem->aligned) {
            posX -= elem->width >> 1;
            posY -= elem->height >> 1;
        }

        submenu_list_t *ps = menu->item->pagestart;
        int others = 0;
        u64 color;
        while (ps && (others++ < itemsList->displayedItems)) {
            if (ps == item)
                color = gTheme->selTextColor;
            else
                color = elem->color;

            if (itemsList->decoratorImage) {
                GSTEXTURE *itemIconTex = getGameImageTexture(itemsList->decoratorImage->cache, menu->item->userdata, &ps->item);
                if (itemIconTex && itemIconTex->Mem)
                    rmDrawPixmap(itemIconTex, posX, posY, elem->aligned, DECORATOR_SIZE, DECORATOR_SIZE, elem->scaled, gDefaultCol);
                else {
                    if (itemsList->decoratorImage->defaultTexture)
                        rmDrawPixmap(&itemsList->decoratorImage->defaultTexture->source, posX, posY, elem->aligned, DECORATOR_SIZE, DECORATOR_SIZE, elem->scaled, gDefaultCol);
                }
                fntRenderString(elem->font, elem->posX + DECORATOR_SIZE, posY, elem->aligned, elem->width, elem->height, submenuItemGetText(&ps->item), color);
            } else
                fntRenderString(elem->font, elem->posX, posY, elem->aligned, elem->width, elem->height, submenuItemGetText(&ps->item), color);

            posY += MENU_ITEM_HEIGHT;
            ps = ps->next;
        }
    }
}

static void initItemsList(const char *themePath, config_set_t *themeConfig, theme_t *theme, theme_element_t *elem, const char *name, const char *decorator)
{
    char elemProp[64];

    items_list_t *itemsList = (items_list_t *)malloc(sizeof(items_list_t));

    if (elem->width == DIM_UNDEF)
        elem->width = screenWidth;

    if (elem->height == DIM_UNDEF)
        elem->height = theme->usedHeight - (MENU_POS_V + HINT_HEIGHT);

    itemsList->displayedItems = elem->height / MENU_ITEM_HEIGHT;
    LOG("THEMES ItemsList %s: displaying %d elems, item height: %d\n", name, itemsList->displayedItems, elem->height);

    itemsList->decorator = NULL;
    snprintf(elemProp, sizeof(elemProp), "%s_decorator", name);
    configGetStr(themeConfig, elemProp, &decorator);
    if (decorator)
        itemsList->decorator = decorator; // Will be used later (thmValidate)

    itemsList->decoratorImage = NULL;

    elem->extended = itemsList;
    // elem->endElem = &endBasic; does the job

    elem->drawElem = &drawItemsList;
}

static void drawItemText(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    if (item) {
        int sourceId;
        item_list_t *support = resolveThemeGameItem(menu->item->userdata, item->item.id, &sourceId);
        if (support != NULL)
            fntRenderString(elem->font, elem->posX, elem->posY, elem->aligned, 0, 0, support->itemGetStartup(support, sourceId), elem->color);
    }
}

static void drawHintText(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    if (gPS5Mode)
        return;

    menu_hint_item_t *hint = menu->item->hints;
    if (hint) {
        int x = elem->posX;

        if (elem->aligned)
            x = guiAlignMenuHints(hint, elem->font, elem->width);

        for (; hint; hint = hint->next) {
            x = guiDrawIconAndText(hint->icon_id, hint->text_id, elem->font, x, elem->posY, elem->color);
            x += elem->width;
        }
    }
}

static void drawInfoHintText(struct menu_list *menu, struct submenu_list *item, config_set_t *config, struct theme_element *elem)
{
    int infoHints[2] = {_STR_RUN, _STR_BACK};
    int infoIcons[2] = {CIRCLE_ICON, CROSS_ICON};
    int x = elem->posX;

    if (elem->aligned)
        x = guiAlignSubMenuHints(2, infoHints, infoIcons, elem->font, elem->width, 1);

    x = guiDrawIconAndText(gSelectButton == KEY_CIRCLE ? infoIcons[0] : infoIcons[1], infoHints[0], elem->font, x, elem->posY, elem->color);
    x += elem->width;
    x = guiDrawIconAndText(gSelectButton == KEY_CIRCLE ? infoIcons[1] : infoIcons[0], infoHints[1], elem->font, x, elem->posY, elem->color);
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

static void validateBackgroundElems(const char *themePath, config_set_t *themeConfig, theme_t *theme, theme_elems_t *mainElems, theme_elems_t *infoElems)
{
    if (!mainElems->first || (mainElems->first->type != ELEM_TYPE_BACKGROUND)) {
        LOG("THEMES No valid background found for main, add default BG_ART\n");
        theme_element_t *backgroundElem = initBasic(themePath, themeConfig, theme, "bg", ELEM_TYPE_BACKGROUND, 0, 0, ALIGN_NONE, screenWidth, screenHeight, SCALING_NONE, gDefaultCol, theme->fonts[0]);
        initBackground(themePath, themeConfig, theme, backgroundElem, "bg", "BG", 1, NULL);
        backgroundElem->next = mainElems->first;
        mainElems->first = backgroundElem;
    }

    if (infoElems->first) {
        if (infoElems->first->type != ELEM_TYPE_BACKGROUND) {
            LOG("THEMES No valid background found for info, add default BG_ART\n");
            theme_element_t *backgroundElem = initBasic(themePath, themeConfig, theme, "bg", ELEM_TYPE_BACKGROUND, 0, 0, ALIGN_NONE, screenWidth, screenHeight, SCALING_NONE, gDefaultCol, theme->fonts[0]);
            initBackground(themePath, themeConfig, theme, backgroundElem, "bg", "BG", 1, NULL);
            backgroundElem->next = infoElems->first;
            infoElems->first = backgroundElem;
        }
    }
}

static void validateItemsList(const char *themePath, config_set_t *themeConfig, theme_t *theme, theme_element_t *list, theme_elems_t *mainElems)
{
    if (list) {
        items_list_t *itemsList = (items_list_t *)list->extended;
        if (itemsList->decorator) {
            // Second pass to find the decorator
            theme_element_t *decoratorElem = mainElems->first;
            while (decoratorElem) {
                if (decoratorElem->type == ELEM_TYPE_GAME_IMAGE) {
                    mutable_image_t *gameImage = (mutable_image_t *)decoratorElem->extended;
                    if (!strcmp(itemsList->decorator, gameImage->cache->suffix)) {
                        // if user want to cache less than displayed items, then disable itemslist icons, if not would load constantly
                        if (gameImage->cache->count >= itemsList->displayedItems)
                            itemsList->decoratorImage = gameImage;
                        break;
                    }
                }

                decoratorElem = decoratorElem->next;
            }
            itemsList->decorator = NULL;
        }
        if (!itemsList->decoratorImage) {
            theme_element_t *decoratorElem = mainElems->first;
            while (decoratorElem) {
                if (decoratorElem->type == ELEM_TYPE_GAME_IMAGE) {
                    mutable_image_t *gameImage = (mutable_image_t *)decoratorElem->extended;
                    if (gameImage->cache && (!strcmp(gameImage->cache->suffix, "COV") || !strcmp(gameImage->cache->suffix, "ICO"))) {
                        itemsList->decoratorImage = gameImage;
                        break;
                    }
                }
                decoratorElem = decoratorElem->next;
            }
        }
    } else {
        LOG("THEMES No itemsList found, adding a default one\n");
        list = initBasic(themePath, themeConfig, theme, "il", ELEM_TYPE_ITEMS_LIST, 42, 42, ALIGN_NONE, 373, 316, SCALING_RATIO, theme->textColor, theme->fonts[0]);
        initItemsList(themePath, themeConfig, theme, list, "il", NULL);
        list->next = mainElems->first->next; // Position the itemsList as second element (right after the Background)
        mainElems->first->next = list;
    }
}

static void validateGUIElems(const char *themePath, config_set_t *themeConfig, theme_t *theme)
{
    // 1. check we have a valid Background elements
    validateBackgroundElems(themePath, themeConfig, theme, &theme->mainElems, &theme->infoElems);
    validateBackgroundElems(themePath, themeConfig, theme, &theme->appsMainElems, &theme->appsInfoElems);

    // 2. check we have a valid ItemsList element, and link its decorator to the target element
    validateItemsList(themePath, themeConfig, theme, theme->gamesItemsList, &theme->mainElems);
    validateItemsList(themePath, themeConfig, theme, theme->appsItemsList, &theme->appsMainElems);
}

static int addGUIElem(const char *themePath, config_set_t *themeConfig, theme_t *theme, theme_elems_t *elems, const char *type, const char *name)
{
    int enabled = 1;
    char elemProp[64];
    theme_element_t *elem = NULL;

    snprintf(elemProp, sizeof(elemProp), "%s_enabled", name);
    configGetInt(themeConfig, elemProp, &enabled);

    if (enabled) {
        snprintf(elemProp, sizeof(elemProp), "%s_type", name);
        configGetStr(themeConfig, elemProp, &type);
        if (type) {
            if (!strcmp(elementsType[ELEM_TYPE_ATTRIBUTE_TEXT], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_ATTRIBUTE_TEXT, 0, 0, ALIGN_CENTER, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, theme->textColor, theme->fonts[0]);
                initAttributeText(themePath, themeConfig, theme, elem, name);
            } else if (!strcmp(elementsType[ELEM_TYPE_STATIC_TEXT], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_STATIC_TEXT, 0, 0, ALIGN_CENTER, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, theme->textColor, theme->fonts[0]);
                initStaticText(themePath, themeConfig, theme, elem, name);
            } else if (!strcmp(elementsType[ELEM_TYPE_GAME_COUNT_TEXT], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_STATIC_TEXT, 0, 0, ALIGN_CENTER, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, theme->textColor, theme->fonts[0]);
                initGameCountText(themePath, themeConfig, theme, elem, name);
            } else if (!strcmp(elementsType[ELEM_TYPE_ATTRIBUTE_IMAGE], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_ATTRIBUTE_IMAGE, 0, 0, ALIGN_CENTER, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, gDefaultCol, theme->fonts[0]);
                initAttributeImage(themePath, themeConfig, theme, elem, name);
            } else if (!strcmp(elementsType[ELEM_TYPE_GAME_IMAGE], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_GAME_IMAGE, 0, 0, ALIGN_CENTER, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, gDefaultCol, theme->fonts[0]);
                initGameImage(themePath, themeConfig, theme, elem, name, NULL, 1, NULL, NULL);
            } else if (!strcmp(elementsType[ELEM_TYPE_STATIC_IMAGE], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_STATIC_IMAGE, 0, 0, ALIGN_CENTER, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, gDefaultCol, theme->fonts[0]);
                initStaticImage(themePath, themeConfig, theme, elem, name, NULL);
            } else if (!strcmp(elementsType[ELEM_TYPE_BACKGROUND], type)) {
                if (!elems->first) { // Background elem can only be the first one
                    elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_BACKGROUND, 0, 0, ALIGN_NONE, screenWidth, screenHeight, SCALING_NONE, gDefaultCol, theme->fonts[0]);
                    initBackground(themePath, themeConfig, theme, elem, name, NULL, 1, NULL);
                }
            } else if (!strcmp(elementsType[ELEM_TYPE_MENU_ICON], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_MENU_ICON, screenWidth >> 1, 400, ALIGN_CENTER, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, gDefaultCol, theme->fonts[0]);
                elem->drawElem = &drawMenuIcon;
            } else if (!strcmp(elementsType[ELEM_TYPE_MENU_TEXT], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_MENU_TEXT, screenWidth >> 1, 20, ALIGN_CENTER, 200, 20, SCALING_RATIO, theme->textColor, theme->fonts[0]);
                elem->drawElem = &drawMenuText;
            } else if (!strcmp(elementsType[ELEM_TYPE_ITEMS_LIST], type)) {
                if (!theme->gamesItemsList) {
                    elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_ITEMS_LIST, 0, 0, ALIGN_NONE, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, theme->textColor, theme->fonts[0]);
                    initItemsList(themePath, themeConfig, theme, elem, name, NULL);
                    theme->gamesItemsList = elem;
                } else if (!theme->appsItemsList) {
                    elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_ITEMS_LIST, 42, 42, ALIGN_NONE, 400, 360, SCALING_RATIO, theme->textColor, theme->fonts[0]);
                    initItemsList(themePath, themeConfig, theme, elem, name, NULL);
                    theme->appsItemsList = elem;
                }
            } else if (!strcmp(elementsType[ELEM_TYPE_ITEM_ICON], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_GAME_IMAGE, 0, 0, ALIGN_CENTER, 64, 64, SCALING_RATIO, gDefaultCol, theme->fonts[0]);
                initGameImage(themePath, themeConfig, theme, elem, name, "ICO", 20, NULL, NULL);
            } else if (!strcmp(elementsType[ELEM_TYPE_ITEM_COVER], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_GAME_IMAGE, 0, 0, ALIGN_CENTER, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, gDefaultCol, theme->fonts[0]);
                initGameImage(themePath, themeConfig, theme, elem, name, "COV", 10, NULL, NULL);
            } else if (!strcmp(elementsType[ELEM_TYPE_ITEM_TEXT], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_ITEM_TEXT, 0, 0, ALIGN_CENTER, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, theme->textColor, theme->fonts[0]);
                elem->drawElem = &drawItemText;
            } else if (!strcmp(elementsType[ELEM_TYPE_HINT_TEXT], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_HINT_TEXT, 16, -HINT_HEIGHT, ALIGN_NONE, 12, 20, SCALING_RATIO, theme->textColor, theme->fonts[0]);
                elem->drawElem = &drawHintText;
            } else if (!strcmp(elementsType[ELEM_TYPE_INFO_HINT_TEXT], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_INFO_HINT_TEXT, 16, -HINT_HEIGHT, ALIGN_NONE, 12, 20, SCALING_RATIO, theme->textColor, theme->fonts[0]);
                elem->drawElem = &drawInfoHintText;
            } else if (!strcmp(elementsType[ELEM_TYPE_LOADING_ICON], type)) {
                if (!theme->loadingIcon)
                    theme->loadingIcon = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_LOADING_ICON, -40, -60, ALIGN_CENTER, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, gDefaultCol, theme->fonts[0]);
            } else if (!strcmp(elementsType[ELEM_TYPE_BDM_INDEX], type)) {
                elem = initBasic(themePath, themeConfig, theme, name, ELEM_TYPE_BDM_INDEX, screenWidth >> 1, 355, ALIGN_CENTER, DIM_UNDEF, DIM_UNDEF, SCALING_RATIO, gDefaultCol, theme->fonts[0]);
                elem->drawElem = &drawBDMIndex;
            }

            if (elem) {
                if (!elems->first)
                    elems->first = elem;

                if (!elems->last)
                    elems->last = elem;
                else {
                    elems->last->next = elem;
                    elems->last = elem;
                }
            }
        } else
            return 0; // ends the reading of elements
    }

    return 1;
}

static void freeGUIElems(theme_elems_t *elems)
{
    theme_element_t *elem = elems->first;
    while (elem) {
        elems->first = elem->next;
        elem->endElem(elem);
        elem = elems->first;
    }
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

GSTEXTURE *thmGetTexture(unsigned int id)
{
    if (id >= TEXTURES_COUNT)
        return NULL;
    else {
        // see if the texture is valid
        GSTEXTURE *txt = &gTheme->textures[id];

        if (txt->Mem)
            return txt;
        else
            return NULL;
    }
}

static void thmFree(theme_t *theme)
{
    if (theme) {
        int i;
        for (i = 0; i < gNetCacheCount; i++) {
            unloadPS5CoverTexture(&gNetCache[i]);
            unloadPS5LogoTexture(&gNetCache[i]);
        }
        gNetCacheCount = 0;
        // free elements
        freeGUIElems(&theme->mainElems);
        freeGUIElems(&theme->infoElems);
        freeGUIElems(&theme->appsMainElems);
        freeGUIElems(&theme->appsInfoElems);

        // free textures
        GSTEXTURE *texture;
        int id = 0;
        for (; id < TEXTURES_COUNT; id++) {
            texture = &theme->textures[id];
            if (texture->Mem != NULL) {
                rmUnloadTexture(texture);
                texFree(texture);
            }
        }

        // free fonts
        for (id = 0; id < THM_MAX_FONTS; ++id)
            fntRelease(theme->fonts[id]);

        free(theme);
    }
}

static int thmReadEntry(int index, const char *path, const char *separator, const char *name, unsigned char d_type)
{
    if (d_type == DT_DIR && strstr(name, "thm_")) {
        theme_file_t *currTheme = &themes[nThemes + index];

        int length = strlen(name) - 4 + 1;
        currTheme->name = (char *)malloc(length * sizeof(char));
        memcpy(currTheme->name, name + 4, length);
        currTheme->name[length - 1] = '\0';

        length = strlen(path) + 1 + strlen(name) + 1 + 1;
        currTheme->filePath = (char *)malloc(length * sizeof(char));
        sprintf(currTheme->filePath, "%s%s%s%s", path, separator, name, separator);

        LOG("THEMES Theme found: %s\n", currTheme->filePath);

        index++;
    }
    return index;
}

/* themePath must contains the leading separator (as it is dependent of the device, we can't know here) */
static int thmLoadResource(GSTEXTURE *texture, int texId, const char *themePath, short psm, int useDefault)
{
    int success = -1;

    if (themePath != NULL)
        success = texDiscoverLoad(texture, themePath, texId); // only set success here

    if ((success < 0) && useDefault)
        texLoadInternal(texture, texId); // we don't mind the result of "default"

    return success;
}

static void thmSetColors(theme_t *theme)
{
    memcpy(theme->bgColor, gDefaultBgColor, 3);
    theme->textColor = GS_SETREG_RGBA(gDefaultTextColor[0], gDefaultTextColor[1], gDefaultTextColor[2], 0x80);
    theme->uiTextColor = GS_SETREG_RGBA(gDefaultUITextColor[0], gDefaultUITextColor[1], gDefaultUITextColor[2], 0x80);
    theme->selTextColor = GS_SETREG_RGBA(gDefaultSelTextColor[0], gDefaultSelTextColor[1], gDefaultSelTextColor[2], 0x80);

    theme_element_t *elem = theme->mainElems.first;
    while (elem) {
        elem->color = theme->textColor;
        elem = elem->next;
    }
}

static void thmLoadFonts(config_set_t *themeConfig, const char *themePath, theme_t *theme)
{
    int fntID; // theme side font id, not the fntSys handle
    for (fntID = 0; fntID < THM_MAX_FONTS; ++fntID) {
        // does the font by the key exist?
        char fntKey[16];

        if (fntID == 0) {
            snprintf(fntKey, sizeof(fntKey), "default_font");
            theme->fonts[0] = FNT_DEFAULT;
        } else {
            snprintf(fntKey, sizeof(fntKey), "font%d", fntID);
            theme->fonts[fntID] = theme->fonts[0];
        }

        char fullPath[128];
        const char *fntFile;
        if (configGetStr(themeConfig, fntKey, &fntFile)) {
            snprintf(fullPath, sizeof(fullPath), "%s%s", themePath, fntFile);

            int fontSize;
            char sizeKey[64];
            if (fntID == 0)
                snprintf(sizeKey, sizeof(sizeKey), "default_font_size");
            else
                snprintf(sizeKey, sizeof(sizeKey), "font%d_size", fntID);

            if (!configGetInt(themeConfig, sizeKey, &fontSize) || fontSize <= 0)
                fontSize = FNTSYS_DEFAULT_SIZE;

            int fntHandle = fntLoadFile(fullPath, fontSize);
            // Do we have a valid font? Assign the font handle to the theme font slot
            if (fntHandle != FNT_ERROR)
                theme->fonts[fntID] = fntHandle;
        }
    }
}

static void thmLoad(const char *themePath)
{
    LOG("THEMES Load theme path=%s\n", themePath);
    char path[256];
    theme_t *curT = gTheme;
    theme_t *newT = (theme_t *)malloc(sizeof(theme_t));
    memset(newT, 0, sizeof(theme_t));

    newT->useDefault = 1;
    newT->usedHeight = 480;
    thmSetColors(newT);
    newT->mainElems.first = NULL;
    newT->mainElems.last = NULL;
    newT->infoElems.first = NULL;
    newT->infoElems.last = NULL;
    newT->appsMainElems.first = NULL;
    newT->appsMainElems.last = NULL;
    newT->appsInfoElems.first = NULL;
    newT->appsInfoElems.last = NULL;
    newT->gameCacheCount = 0;
    newT->itemsList = NULL;
    newT->gamesItemsList = NULL;
    newT->appsItemsList = NULL;
    newT->loadingIconCount = 1;

    config_set_t *themeConfig = NULL;
    if (!themePath) {
        // No theme specified. Prepare and load the default theme.
        themeConfig = configAlloc(0, NULL, NULL);
        configReadBuffer(themeConfig, &conf_theme_OPL_cfg, size_conf_theme_OPL_cfg);
    } else {
        snprintf(path, sizeof(path), "%sconf_theme.cfg", themePath);
        themeConfig = configAlloc(0, NULL, path);
        configRead(themeConfig); // try to load the theme config file. If it does not exist, defaults will be used.
    }

    int intValue;
    if (configGetInt(themeConfig, "use_default", &intValue))
        newT->useDefault = intValue;

    if (configGetInt(themeConfig, "use_real_height", &intValue)) {
        if (intValue)
            newT->usedHeight = screenHeight;
    }

    configGetColor(themeConfig, "bg_color", newT->bgColor);

    unsigned char color[3];
    if (configGetColor(themeConfig, "text_color", color))
        newT->textColor = GS_SETREG_RGBA(color[0], color[1], color[2], 0x80);

    if (configGetColor(themeConfig, "ui_text_color", color))
        newT->uiTextColor = GS_SETREG_RGBA(color[0], color[1], color[2], 0x80);

    if (configGetColor(themeConfig, "sel_text_color", color))
        newT->selTextColor = GS_SETREG_RGBA(color[0], color[1], color[2], 0x80);

    // before loading the element definitions, we have to have the fonts prepared
    // for that, we load the fonts and a translation table
    if (themePath)
        thmLoadFonts(themeConfig, themePath, newT);

    int i = 1, j;
    snprintf(path, sizeof(path), "main0");
    while (addGUIElem(themePath, themeConfig, newT, &newT->mainElems, NULL, path))
        snprintf(path, sizeof(path), "main%d", i++);

    for (j = 0; j < i; j++) {
        snprintf(path, sizeof(path), "appsMain%d", j);

        if (addGUIElem(themePath, themeConfig, newT, &newT->appsMainElems, NULL, path))
            continue;
        else {
            snprintf(path, sizeof(path), "main%d", j);
            addGUIElem(themePath, themeConfig, newT, &newT->appsMainElems, NULL, path);
        }
    }

    i = 1;
    snprintf(path, sizeof(path), "info0");
    while (addGUIElem(themePath, themeConfig, newT, &newT->infoElems, NULL, path))
        snprintf(path, sizeof(path), "info%d", i++);

    for (j = 0; j < i; j++) {
        snprintf(path, sizeof(path), "appsInfo%d", j);

        if (addGUIElem(themePath, themeConfig, newT, &newT->appsInfoElems, NULL, path))
            continue;
        else {
            snprintf(path, sizeof(path), "info%d", j);
            addGUIElem(themePath, themeConfig, newT, &newT->appsInfoElems, NULL, path);
        }
    }

    if (themePath)
        validateGUIElems(themePath, themeConfig, newT);

    newT->itemsList = newT->gamesItemsList;

    configFree(themeConfig);

    LOG("THEMES Number of cache: %d\n", newT->gameCacheCount);
    LOG("THEMES Used height: %d\n", newT->usedHeight);

    // default all to not loaded...
    for (i = 0; i < TEXTURES_COUNT; i++)
        newT->textures[i].Mem = NULL;

    // LOGO, loaded here to avoid flickering during startup with device in AUTO + theme set
    texLoadInternal(&newT->textures[LOGO_PICTURE], LOGO_PICTURE);

    // First start with busy icon
    thmLoadResource(&newT->textures[LOADER_ICON], LOADER_ICON, themePath, GS_PSM_CT32, newT->useDefault);
    newT->loadingIconCount = 1;

    // Customizable icons
    for (i = BDM_ICON; i <= START_ICON; i++)
        thmLoadResource(&newT->textures[i], i, themePath, GS_PSM_CT32, newT->useDefault);

    /* Not customizable icons - currently unused.
    for (i = L1_ICON; i <= R3_ICON; i++)
        thmLoadResource(&newT->textures[i], i, NULL, GS_PSM_CT32, 1); */

    if (!themePath)
        for (i = ELF_FORMAT; i <= VMODE_PAL; i++)
            thmLoadResource(&newT->textures[i], i, NULL, GS_PSM_CT32, 1);

    gTheme = newT;
    thmFree(curT);
}

static void thmRebuildGuiNames(void)
{
    if (guiThemesNames)
        free(guiThemesNames);

    // build the themes name list
    guiThemesNames = (const char **)malloc((nThemes + 2) * sizeof(char **));

    // add default internal
    guiThemesNames[0] = "<OPL>";

    int i = 0;
    for (; i < nThemes; i++) {
        guiThemesNames[i + 1] = themes[i].name;
    }

    guiThemesNames[nThemes + 1] = NULL;
}

int thmAddElements(char *path, const char *separator, int forceRefresh)
{
    int result, i;

    result = listDir(path, separator, THM_MAX_FILES - nThemes, &thmReadEntry);
    nThemes += result;
    thmRebuildGuiNames();

    const char *temp;
    if (configGetStr(configGetByType(CONFIG_OPL), "theme", &temp)) {
        LOG("THEMES Trying to set again theme: %s\n", temp);
        if (thmSetGuiValue(thmFindGuiID(temp), 0) && forceRefresh) {
            for (i = 0; i < MODE_COUNT; i++)
                moduleUpdateMenu(i, 1, 0);
        }
    }

    return result;
}

void thmInit(void)
{
    LOG("THEMES Init\n");
    gTheme = NULL;

    thmReloadScreenExtents();

    // initialize default internal
    thmLoad(NULL);

    thmAddElements(gBaseMCDir, "/", 0);
}

void thmReinit(const char *path)
{
    if (path == NULL)
        return;

    thmLoad(NULL);
    guiThemeID = 0;

    int i = 0;
    while (i < nThemes) {
        if (strncmp(themes[i].filePath, path, strlen(path)) == 0) {
            LOG("THEMES Remove theme: %s\n", themes[i].filePath);
            nThemes--;
            free(themes[i].name);
            themes[i].name = themes[nThemes].name;
            themes[nThemes].name = NULL;
            free(themes[i].filePath);
            themes[i].filePath = themes[nThemes].filePath;
            themes[nThemes].filePath = NULL;
        } else
            i++;
    }

    thmRebuildGuiNames();
}

void thmReloadScreenExtents(void)
{
    rmGetScreenExtents(&screenWidth, &screenHeight);
}

const char *thmGetValue(void)
{
    return guiThemesNames[guiThemeID];
}

int thmSetGuiValue(int themeID, int reload)
{
    if (themeID != -1) {
        if (guiThemeID != themeID || reload) {
            thmLoad(themeID != 0 ? themes[themeID - 1].filePath : NULL);

            guiThemeID = themeID;
            return 1;
        } else if (guiThemeID == 0)
            thmSetColors(gTheme);
    }
    return 0;
}

int thmGetGuiValue(void)
{
    return guiThemeID;
}

int thmFindGuiID(const char *theme)
{
    if (theme) {
        int i = 0;
        for (; i < nThemes; i++) {
            if (strcasecmp(themes[i].name, theme) == 0)
                return i + 1;
        }
    }
    return 0;
}

const char **thmGetGuiList(void)
{
    return guiThemesNames;
}

char *thmGetFilePath(int themeID)
{
    theme_file_t *currTheme = &themes[themeID - 1];
    char *path = currTheme->filePath;

    return path;
}

void thmEnd(void)
{
    thmFree(gTheme);

    int i = 0;
    for (; i < nThemes; i++) {
        free(themes[i].name);
        free(themes[i].filePath);
    }

    free(guiThemesNames);

    if (gPS5MasksInitialized) {
        ps5FreeLoadedTexture(&gPS5MaskTex);
        ps5FreeLoadedTexture(&gPS5InvMaskTex);
        ps5FreeLoadedTexture(&gAeroBorderTex);
        ps5FreeLoadedTexture(&gAeroBgTex);
        ps5FreeLoadedTexture(&gAeroGlossTex);
        ps5FreeLoadedTexture(&gAeroBubbleTex);
        ps5FreeLoadedTexture(&gAeroWaveTex);
        ps5FreeLoadedTexture(&gAeroGlowTex);
        ps5FreeLoadedTexture(&gAeroDiscTex);
        ps5FreeLoadedTexture(&gAeroSparkleTex);
        gPS5MasksInitialized = 0;
    }

    extern GSTEXTURE gPS5InstagramTex;
    extern int gPS5InstagramTexLoaded;
    if (gPS5InstagramTexLoaded) {
        texFree(&gPS5InstagramTex);
        gPS5InstagramTexLoaded = 0;
    }
}

void playPS5LaunchTransition(const char *gameTitle)
{
    sfxPlay(SFX_GAME_LAUNCH);
    net_req_t *cacheEntry = NULL;
    u8 cR = 32, cG = 166, cB = 242;
    u8 bR = 32, bG = 166, bB = 242;

    extern int gPS5Mode;
    if (gPS5Mode) {
        getGameColors(gameTitle, &cR, &cG, &cB, &bR, &bG, &bB);
        cacheEntry = findNetCacheEntry(gameTitle);
    }

    int frame;
    const int total_frames = 35;
    for (frame = 0; frame <= total_frames; frame++) {
        float t = (float)frame / (float)total_frames;
        float ease = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);

        // Zoom cleanly from the centered 4:3 hero card position!
        float startW = (float)ps5CarouselSquareWidthForHeight(158);
        float startH = 158.0f;
        float startX = 292.0f - startW * 0.5f;
        float startY = 86.0f;

        float currX = startX + ease * (0.0f - startX);
        float currY = startY + ease * (0.0f - startY);
        float currSizeW = startW + ease * ((float)screenWidth - startW);
        float currSizeH = startH + ease * ((float)screenHeight - startH);
        int currR = 12;

        guiStartFrame();

        if (gPS5Mode) {
            extern u8 gPS5BgColorR;
            extern u8 gPS5BgColorG;
            extern u8 gPS5BgColorB;
            gPS5BgColorR = bR;
            gPS5BgColorG = bG;
            gPS5BgColorB = bB;
        }
        guiDrawBGPlasma();

        int hasCover = (cacheEntry && cacheEntry->hasTex == 1);
        if (hasCover) {
            rmDrawRoundedCover(&cacheEntry->coverTex, (int)currX, (int)currY, (int)currSizeW, (int)currSizeH, currR);
        } else {
            thmDrawAeroGlassPanelWide((int)currX, (int)currY, (int)currSizeW, (int)currSizeH, currR,
                                      GS_SETREG_RGBA(cR, cG, cB, 0x7A), GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80), 0x48);
        }

        // Bright Frutiger Aero aqua-white bloom transitioning into game boot
        {
            float bloomT = t * 1.4f;
            if (bloomT > 1.0f) bloomT = 1.0f;
            int bloomAlpha = (int)(bloomT * 128.0f);
            if (bloomAlpha > 128) bloomAlpha = 128;
            if (bloomAlpha < 0) bloomAlpha = 0;
            rmDrawRect(0, 0, screenWidth, screenHeight, GS_SETREG_RGBA(0xD8, 0xF6, 0xFF, bloomAlpha));
        }

        guiEndFrame();
    }
}

void drawPS5LaunchLoadingFrame(unsigned int frame, int alpha)
{
    GSTEXTURE *loader = thmGetTexture(LOADER_ICON);
    int loaderSize = 18;
    int loaderX = (screenWidth - 48 - (loaderSize / 2)) * 4 / rmGetAspectWidth();
    int loaderY = screenHeight - 47;
    float angle = (float)frame * 0.16f;
    int font = thmGetPS5RegFont();

    if (alpha < 0)
        alpha = 0;
    else if (alpha > 0x80)
        alpha = 0x80;

    guiStartFrame();
    thmDrawAeroBackground();
    if (alpha > 0) {
        int pillW = 220;
        int pillH = 38;
        int pillX = (screenWidth - pillW) / 2;
        int pillY = (screenHeight - pillH) / 2;
        thmDrawAeroGlassPanelWide(pillX, pillY, pillW, pillH, 16,
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, (alpha * 0x58) / 0x80),
                                  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, (alpha * 0x74) / 0x80),
                                  (alpha * 0x3C) / 0x80);
        if (font >= 0) {
            fntRenderString(font, screenWidth / 2, pillY + pillH / 2,
                            ALIGN_HCENTER | ALIGN_VCENTER, 0, 0, "Starting game...",
                            AERO_FONT_RGBA(0x0E, 0x4E, 0x82, alpha));
        }
    }
    if (loader != NULL && loader->Mem != NULL && alpha > 0)
        rmDrawRotatedPixmap(loader, loaderX, loaderY, loaderSize, loaderSize, angle, GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, alpha));
    guiEndFrame();
}
