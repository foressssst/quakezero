// Shared by the cgame and UI VMs. Read palettes as data, never execute them.
#ifndef BG_BRIGHT_H
#define BG_BRIGHT_H

typedef struct {
    byte items[MAX_ITEMS][4];
    byte weapons[WP_NUM_WEAPONS][4];
} brightPalette_t;

static void Bright_WeaponColor(byte out[4], const byte color[4], float brightness) {
    int i;

    brightness = brightness < 0.0f ? 0.0f : (brightness > 1.0f ? 1.0f : brightness);
    for (i = 0; i < 3; i++) {
        out[i] = (byte)(color[i] * brightness + 0.5f);
    }
    out[3] = color[3];
}

static qboolean Bright_ParseColor(char* value, byte rgba[4]) {
    int i, len, digit;
    char* p = value;

    rgba[3] = 255;
    if (*p == '#') {
        p++;
    } else if (!Q_stricmpn(p, "0x", 2)) {
        p += 2;
    }
    len = (int)strlen(p);
    if ((len == 6 || len == 8) && !strchr(p, ' ') && !strchr(p, '\t')) {
        for (i = 0; i < len; i++) {
            digit = p[i];
            if (digit >= '0' && digit <= '9') {
                digit -= '0';
            } else if (digit >= 'a' && digit <= 'f') {
                digit -= 'a' - 10;
            } else if (digit >= 'A' && digit <= 'F') {
                digit -= 'A' - 10;
            } else {
                return qfalse;
            }
            if (i & 1) {
                rgba[i / 2] |= digit;
            } else {
                rgba[i / 2] = digit << 4;
            }
        }
        return qtrue;
    }

    // OSP2-BE also accepts three or four normalized decimal components.
    if (p != value) {
        return qfalse;
    }
    for (i = 0; i < 4 && *p; i++) {
        char* start = p;
        int dots = 0, digits = 0;
        float component;

        while (*p && *p != ' ' && *p != '\t') {
            if (*p >= '0' && *p <= '9') {
                digits++;
            } else if (*p != '.' || ++dots > 1) {
                return qfalse;
            }
            p++;
        }
        if (!digits) {
            return qfalse;
        }
        component = atof(start);
        if (!(component >= 0 && component <= 1)) {
            return qfalse;
        }
        rgba[i] = (byte)(component * 255 + 0.5f);
        while (*p == ' ' || *p == '\t') {
            p++;
        }
    }
    return i >= 3 && !*p;
}

static void Bright_ParseLine(brightPalette_t* palette, char* line, int number) {
    char *name, *end;
    int i;
    byte rgba[4];

    while (*line == ' ' || *line == '\t') {
        line++;
    }
    if (!Q_stricmpn(line, "brightcolor_", 12)) {
        line += 12;
    }
    name = line;
    while (*line && *line != ' ' && *line != '\t' && *line != '=') {
        line++;
    }
    if (!*line) {
        return;
    }
    *line++ = 0;
    for (i = 1; i < bg_numItems; i++) {
        const gitem_t* item = &bg_itemlist[i];
        if (!item->classname || Q_stricmp(name, item->classname)) {
            continue;
        }
        while (*line == ' ' || *line == '\t' || *line == '=') {
            line++;
        }
        end = line;
        while (*end && *end != ';' && !(end[0] == '/' && end[1] == '/') &&
               !(end > line && *end == '#')) {
            end++;
        }
        while (end > line && (end[-1] == ' ' || end[-1] == '\t')) {
            end--;
        }
        *end = 0;
        if (!Bright_ParseColor(line, rgba)) {
            Com_Printf("Invalid bright color for %s on line %d\n", name, number);
            return;
        }
        memcpy(palette->items[i], rgba, 4);
        if (item->giType == IT_WEAPON && item->giTag > WP_NONE && item->giTag < WP_NUM_WEAPONS) {
            memcpy(palette->weapons[item->giTag], rgba, 4);
        }
        return;
    }
}

static void Bright_LoadPalette(brightPalette_t* palette) {
    static char data[65536];
    char path[MAX_QPATH], name[MAX_CVAR_VALUE_STRING], *line, *p;
    fileHandle_t file = 0;
    int i, len, number = 1;

    for (i = 0; i < WP_NUM_WEAPONS; i++) {
        memcpy(palette->weapons[i], bg_brightWeaponColors[i], 3);
        palette->weapons[i][3] = 255;
    }
    trap_Cvar_VariableStringBuffer("cg_brightItemsConfig", name, sizeof(name));
    if (!name[0]) {
        Q_strncpyz(name, "default", sizeof(name));
    }
    if (strlen(name) + sizeof("brightitems/.cfg") > sizeof(path) ||
        strchr(name, '/') || strchr(name, '\\') || strchr(name, ':') || strstr(name, "..")) {
        Com_Printf("Invalid bright palette name: %s\n", name);
        return;
    }
    Com_sprintf(path, sizeof(path), "brightitems/%s.cfg", name);
    len = trap_FS_FOpenFile(path, &file, FS_READ);
    if (!file || len < 0 || len >= (int)sizeof(data)) {
        if (file) {
            trap_FS_FCloseFile(file);
        }
        Com_Printf("Cannot load %s (missing or too large), using built-in colors\n", path);
        return;
    }
    trap_FS_Read(data, len, file);
    trap_FS_FCloseFile(file);
    data[len] = 0;
    line = data;
    if (!strncmp(line, "\xef\xbb\xbf", 3)) {
        line += 3;
    }
    for (p = line; ; p++) {
        char ch = *p;
        if (!ch || ch == '\n' || ch == '\r') {
            *p = 0;
            Bright_ParseLine(palette, line, number++);
            if (!ch) {
                break;
            }
            if (ch == '\r' && p[1] == '\n') {
                p++;
            }
            line = p + 1;
        }
    }
}

#endif
