"""Compile Godot translations for the ASCII bitmap atlas used by the 3DS."""
import csv
import json
import re
import unicodedata
from pathlib import Path

from PIL import ImageFont
from loc_arabic import clusters, visual_line
from loc_font_assets import LocaleFont, export_loc_font

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT.parent / "Regenesisresources"
LANGUAGES = ("en", "es", "pt", "zh", "fr", "de", "ru", "pl", "ja", "ar", "ko")
LATIN_LANGUAGES = ("en", "es", "pt", "fr", "de", "pl")
GLYPHS = range(32, 127)
# dialog.tscn uses MegamaxJones at 8 px with one pixel of glyph spacing.
FONT_SIZE = 8
GLYPH_SPACING = 1
ASCII_EQUIVALENTS = str.maketrans({
    "¡": "", "¿": "", "°": " deg.", "ß": "ss", "ẞ": "SS",
    "Œ": "OE", "œ": "oe", "Ł": "L", "ł": "l",
})

# Labels baked into the original sprites and messages specific to the port.
# Columns match LATIN_LANGUAGES.
PORT_LABELS = {
    "startGame": ("START GAME", "INICIAR JUEGO", "INICIAR JOGO", "NOUVELLE PARTIE", "SPIEL STARTEN", "NOWA GRA"),
    "continueGame": ("CONTINUE", "CONTINUAR", "CONTINUAR", "CONTINUER", "FORTSETZEN", "KONTYNUUJ"),
    "optionMode": ("OPTION MODE", "OPCIONES", "OPCOES", "OPTIONS", "OPTIONEN", "OPCJE"),
    "achievements": ("ACHIEVEMENTS", "LOGROS", "CONQUISTAS", "SUCCES", "ERFOLGE", "OSIAGNIECIA"),
    "quit": ("QUIT", "SALIR", "SAIR", "QUITTER", "BEENDEN", "WYJDZ"),
    "results": ("RESULTS", "RESULTADOS", "RESULTADOS", "RESULTATS", "ERGEBNISSE", "WYNIKI"),
    "weaponEnergy": ("WEAPONS ENERGY", "ENERGIA DE ARMAS", "ENERGIA DAS ARMAS", "ENERGIE DES ARMES", "WAFFENENERGIE", "ENERGIA BRONI"),
    "escape": ("ESCAPE", "ESCAPAR", "FUGIR", "QUITTER", "FLUCHT", "UCIECZKA"),
    "saving": ("SAVING...", "GUARDANDO...", "SALVANDO...", "SAUVEGARDE...", "SPEICHERN...", "ZAPISYWANIE..."),
    "saveFailed": ("SAVE FAILED", "ERROR AL GUARDAR", "ERRO AO SALVAR", "ECHEC DE LA SAUVEGARDE", "SPEICHERFEHLER", "BLAD ZAPISU"),
    "saveRetryDiscard": ("A: RETRY   B: DISCARD", "A: REINTENTAR   B: DESCARTAR", "A: TENTAR DE NOVO   B: DESCARTAR",
                         "A: REESSAYER   B: ANNULER", "A: ERNEUT   B: VERWERFEN", "A: PONOW   B: ODRZUC"),
    "modeUnavailable": ("MODE UNAVAILABLE ON 3DS", "MODO NO DISPONIBLE EN 3DS", "MODO INDISPONIVEL NO 3DS",
                        "MODE INDISPONIBLE SUR 3DS", "MODUS AUF 3DS NICHT VERFUEGBAR", "TRYB NIEDOSTEPNY NA 3DS"),
    "difficultyPending": ("DIFFICULTY RULES PENDING ON 3DS", "REGLAS DE DIFICULTAD PENDIENTES EN 3DS",
                          "REGRAS DE DIFICULDADE PENDENTES NO 3DS", "REGLES DE DIFFICULTE EN ATTENTE SUR 3DS",
                          "SCHWIERIGKEITSREGELN AUF 3DS AUSSTEHEND", "REGULY TRUDNOSCI JESZCZE NIEDOSTEPNE NA 3DS"),
    "saveReadError": ("SAVE FILE COULD NOT BE READ", "NO SE PUDO LEER LA PARTIDA", "NAO FOI POSSIVEL LER O SAVE",
                      "LECTURE DE LA SAUVEGARDE IMPOSSIBLE", "SPIELSTAND KONNTE NICHT GELESEN WERDEN", "NIE MOZNA ODCZYTAC ZAPISU"),
    "saveWriteError": ("SAVE FILE COULD NOT BE WRITTEN", "NO SE PUDO GUARDAR LA PARTIDA", "NAO FOI POSSIVEL GRAVAR O SAVE",
                       "ECRITURE DE LA SAUVEGARDE IMPOSSIBLE", "SPIELSTAND KONNTE NICHT GESPEICHERT WERDEN", "NIE MOZNA ZAPISAC GRY"),
    "saveResetError": ("SAVE FILE COULD NOT BE RESET", "NO SE PUDO BORRAR LA PARTIDA", "NAO FOI POSSIVEL APAGAR O SAVE",
                       "EFFACEMENT DE LA SAUVEGARDE IMPOSSIBLE", "SPIELSTAND KONNTE NICHT GELOESCHT WERDEN", "NIE MOZNA USUNAC ZAPISU"),
    "rankLegend": ("LEGEND", "LEYENDA", "LENDA", "LEGENDE", "LEGENDE", "LEGENDA"),
    "rankElite": ("ELITE WARRIOR", "GUERRERO DE ELITE", "GUERREIRO DE ELITE", "GUERRIER D'ELITE", "ELITEKRIEGER", "ELITARNY WOJOWNIK"),
    "rankHunter": ("MAVERICK HUNTER", "CAZADOR MAVERICK", "CACADOR MAVERICK", "CHASSEUR DE MAVERICKS", "MAVERICK-JAEGER", "LOWCA MAVERICKOW"),
    "rankRookie": ("ROOKIE", "NOVATO", "NOVATO", "RECRUE", "ANFAENGER", "NOWICJUSZ"),
    "rankCadet": ("CADET", "CADETE", "CADETE", "CADET", "KADETT", "KADET"),
    "rankTrainee": ("TRAINEE", "APRENDIZ", "APRENDIZ", "APPRENTI", "ANWAERTER", "PRAKTYKANT"),
}

EXTRA_LABELS = {
    # ZH, RU, JA, AR, KO
    "startGame": ("开始游戏", "НАЧАТЬ ИГРУ", "ゲーム開始", "ابدأ اللعبة", "게임 시작"),
    "continueGame": ("继续游戏", "ПРОДОЛЖИТЬ", "つづきから", "متابعة", "계속하기"),
    "optionMode": ("选项", "НАСТРОЙКИ", "オプション", "الخيارات", "옵션"),
    "achievements": ("成就", "ДОСТИЖЕНИЯ", "実績", "الإنجازات", "업적"),
    "quit": ("退出", "ВЫХОД", "終了", "خروج", "나가기"),
    "results": ("结果", "РЕЗУЛЬТАТЫ", "リザルト", "النتائج", "결과"),
    "weaponEnergy": ("武器能量", "ЭНЕРГИЯ ОРУЖИЯ", "武器エネルギー", "طاقة السلاح", "무기 에너지"),
    "escape": ("撤离", "ВЫХОД", "脱出", "انسحاب", "탈출"),
    "saving": ("保存中...", "СОХРАНЕНИЕ...", "セーブ中...", "جار الحفظ...", "저장 중..."),
    "saveFailed": ("保存失败", "ОШИБКА СОХРАНЕНИЯ", "セーブ失敗", "فشل الحفظ", "저장 실패"),
    "saveRetryDiscard": ("A：重试  B：放弃", "A: ПОВТОР  B: ОТМЕНА", "A: 再試行  B: 取消",
                         "A: إعادة المحاولة  B: إلغاء", "A: 재시도  B: 취소"),
    "modeUnavailable": ("3DS 不支持此模式", "РЕЖИМ НЕДОСТУПЕН НА 3DS", "3DSではこのモードは利用不可",
                        "هذا النمط غير متاح على 3DS", "3DS에서 지원하지 않는 모드"),
    "difficultyPending": ("3DS 难度规则尚未实现", "ПРАВИЛА СЛОЖНОСТИ 3DS ЕЩЁ НЕ ГОТОВЫ",
                          "3DSの難易度ルールは準備中", "قواعد الصعوبة على 3DS قيد الإعداد", "3DS 난이도 규칙 준비 중"),
    "saveReadError": ("无法读取存档", "НЕ УДАЛОСЬ ПРОЧИТАТЬ СОХРАНЕНИЕ", "セーブデータを読み込めません",
                      "تعذرت قراءة ملف الحفظ", "저장 파일을 읽을 수 없습니다"),
    "saveWriteError": ("无法写入存档", "НЕ УДАЛОСЬ ЗАПИСАТЬ СОХРАНЕНИЕ", "セーブデータを書き込めません",
                       "تعذرت كتابة ملف الحفظ", "저장 파일을 쓸 수 없습니다"),
    "saveResetError": ("无法删除存档", "НЕ УДАЛОСЬ УДАЛИТЬ СОХРАНЕНИЕ", "セーブデータを消去できません",
                       "تعذر حذف ملف الحفظ", "저장 파일을 삭제할 수 없습니다"),
    "rankLegend": ("传奇", "ЛЕГЕНДА", "伝説", "أسطورة", "전설"),
    "rankElite": ("精英战士", "ЭЛИТНЫЙ БОЕЦ", "精鋭戦士", "مقاتل نخبة", "정예 전사"),
    "rankHunter": ("异常猎人", "ОХОТНИК НА МАВЕРИКОВ", "イレギュラーハンター", "صائد المافريك", "이레귤러 헌터"),
    "rankRookie": ("新手", "НОВИЧОК", "新人", "مبتدئ", "신참"),
    "rankCadet": ("学员", "КАДЕТ", "候補生", "طالب", "후보생"),
    "rankTrainee": ("实习生", "СТАЖЁР", "訓練生", "متدرب", "훈련생"),
}


def normalize(value):
    value = value.replace("\r\n", "\n").replace("\r", "\n")
    value = unicodedata.normalize("NFKD", value.translate(ASCII_EQUIVALENTS))
    return "".join(char for char in value if not unicodedata.combining(char))


def normalize_locale(value, lang):
    if lang in LATIN_LANGUAGES:
        return normalize(value)
    value = unicodedata.normalize("NFC", value.replace("\r\n", "\n").replace("\r", "\n"))
    return "".join(" " if char.isspace() and char != "\n" else char for char in value)


def read_catalogue():
    with (SOURCE / "translations/translations.csv").open(encoding="utf-8-sig", newline="") as source:
        reader = csv.DictReader(source)
        registered = set(re.findall(r'translations\.(\w+)\.translation',
                                    (SOURCE / "project.godot").read_text(encoding="utf-8-sig")))
        columns = reader.fieldnames or []
        column_names = set(columns)
        if len(column_names) != len(columns) or column_names != registered | {"key"}:
            raise ValueError("Translation CSV and project.godot locales disagree")
        script = (SOURCE / "scripts/Menu/options_menu.gd").read_text(encoding="utf-8")
        menu_locales = set(re.findall(r'GameManager.language = "(\w+)"', script))
        if set(LANGUAGES) != registered or menu_locales != registered:
            raise ValueError("The supported locales must match the Godot Options menu and project")
        rows = {}
        for row in reader:
            if None in row or None in row.values():
                raise ValueError(f"Incorrect column count on CSV line {reader.line_num}")
            key = row["key"]
            english = normalize(row["en"])
            if not key.strip() or key in rows or not english.strip():
                raise ValueError(f"Missing or duplicate key, or missing English, on CSV line {reader.line_num}: {key!r}")
            values = tuple(normalize_locale(row[lang], lang) for lang in LANGUAGES)
            rows[key] = tuple(value if value.strip() else english for value in values)
    for key, values in PORT_LABELS.items():
        if key in rows or len(values) != len(LATIN_LANGUAGES) or len(EXTRA_LABELS[key]) != 5:
            raise ValueError(f"Invalid 3DS label: {key}")
        entries = dict(zip(LATIN_LANGUAGES + ("zh", "ru", "ja", "ar", "ko"), values + EXTRA_LABELS[key]))
        rows[key] = tuple(entries[lang] for lang in LANGUAGES)
    for key, values in rows.items():
        for lang, value in zip(LANGUAGES, values):
            if any(char != "\n" and (ord(char) < 32 or
                   (lang in LATIN_LANGUAGES and ord(char) not in GLYPHS)) for char in value):
                raise ValueError(f"Unsupported bitmap glyph in {key} ({lang}): {value!r}")
    return rows


def enum_key(key):
    return re.sub(r"\W+", "_", key, flags=re.ASCII).strip("_")


def wrap_bitmap(value, advance, widths):
    rows = []
    for paragraph in value.split("\n"):
        text = ""
        width = 0
        for word in paragraph.split():
            word_width = sum(advance[char] for char in word)
            if text and width + advance[" "] + word_width > widths[len(rows) % len(widths)]:
                rows.append(text)
                text, width = "", 0
            if text:
                text += " "
                width += advance[" "]
            for char in word:
                if width + advance[char] > widths[len(rows) % len(widths)]:
                    rows.append(text)
                    text, width = "", 0
                text += char
                width += advance[char]
        rows.append(text)
    return rows


def bitmap_font():
    return ImageFont.truetype(str(SOURCE / "assets/fonts/MegamaxJones.ttf"), FONT_SIZE)


def bitmap_advances(font=None):
    if font is None:
        font = bitmap_font()
    return {chr(code): round(font.getlength(chr(code))) + GLYPH_SPACING for code in GLYPHS}


def wrap_localized(text, lang, font, widths):
    if lang != "ar":
        return wrap_bitmap(text, font, widths)
    rows = []
    for paragraph in text.split("\n"):
        current = ""
        for word in paragraph.split():
            candidate = f"{current} {word}" if current else word
            if current and font.width(visual_line(candidate)) > widths[len(rows) % len(widths)]:
                rows.append(visual_line(current))
                current = ""
            if current:
                current += " "
            for cluster in clusters(word):
                if current and font.width(visual_line(current + cluster)) > widths[len(rows) % len(widths)]:
                    rows.append(visual_line(current))
                    current = ""
                current += cluster
        rows.append(visual_line(current))
    return rows


def display_text(text, lang, font, key):
    if lang != "ar":
        return text
    # Prepare the multi-line views in reading order before shaping each line.
    width = 0
    if key.startswith("stageSelectDescription"):
        width = 154
    elif key.startswith(("difficultyInfo2", "gameModeInfo")):
        width = 332
    elif re.fullmatch(r"achievement\d+Description", key):
        width = 338
    elif key.startswith("rank") or key == "resultsSave":
        width = 126 if key.startswith("rank") else 152
    if width:
        return "\n".join(wrap_localized(text, lang, font, (width,)))
    return "\n".join(map(visual_line, text.split("\n")))


def dialogue_data(rows, keys, fonts, used):
    folder = SOURCE / "scripts/Cutscenes/Dialogs"
    dialogue_keys = {key for path in folder.rglob("*.tres")
                     for key in re.findall(r'^text = "([^"]+)"', path.read_text(encoding="utf-8"), re.M)}
    # Four baselines at y=8/22/36/50. The final two avoid either portrait.
    widths = (217, 217, 201, 201)
    indices = [key for key in keys if key in dialogue_keys]
    index_by_key = {key: index for index, key in enumerate(indices)}
    pages, offsets = [], []
    for i, lang in enumerate(LANGUAGES):
        ranges = []
        for key in indices:
            wrapped = wrap_localized(rows[key][i], lang, fonts[lang], widths)
            for row in wrapped:
                used[lang].update(row)
            layout = [wrapped[i:i + len(widths)] for i in range(0, len(wrapped), len(widths))]
            ranges.append(f"{{ {len(pages)}, {len(layout)} }}")
            for page in layout:
                count = sum(map(len, page))
                lines = ", ".join(json.dumps(line) for line in page)
                pages.append(f"    {{ {{ {lines} }}, {count} }},\n")
        offsets.append("    { " + ", ".join(ranges) + " },\n")
    if len(pages) > 65535:
        raise ValueError("Dialog page index exceeds uint16_t")
    index = ", ".join(str(index_by_key.get(key, -1)) for key in keys)
    return (
        f"constexpr int16_t LOC_DIALOG_INDEX[] = {{ {index} }};\n"
        "struct LocDialogRange { uint16_t first, count; };\n"
        f"constexpr LocDialogRange LOC_DIALOG_RANGES[][{len(indices)}] = {{\n"
        + "".join(offsets) + "};\n"
        + "constexpr LocDialogPage LOC_DIALOG_PAGES[] = {\n" + "".join(pages) + "};\n"
    )


def main():
    from make_stage_assets import find_devkitpro, find_tex3ds

    rows = read_catalogue()
    fonts = {lang: bitmap_advances() if lang in LATIN_LANGUAGES else LocaleFont(lang) for lang in LANGUAGES}
    used = {lang: set() for lang in LANGUAGES}
    keys = sorted(rows)
    enums = [enum_key(key) for key in keys]
    if len(enums) != len(set(enums)):
        raise ValueError("LocKey identifiers must be unique")
    lines = [
        "// Generated by tools/make_loc_assets.py.\n#pragma once\n#include <stdint.h>\n\n",
        "enum class LanguageId : uint8_t { " + ", ".join(lang.upper() for lang in LANGUAGES) + ", Count };\n",
        "enum class LocKey : uint16_t {\n    " + ",\n    ".join(enums) + ",\n    Count\n};\n",
        "\n#ifdef LOC_IMPLEMENTATION\nnamespace {\n",
        "constexpr const char* LOC_CODES[] = { " + ", ".join(json.dumps(lang.upper()) for lang in LANGUAGES) + " };\n",
        "constexpr const char* LOC_KEYS[] = {\n    " + ",\n    ".join(map(json.dumps, keys)) + "\n};\n",
        "constexpr const char* LOC_TEXT[][unsigned(LocKey::Count)] = {\n",
    ]
    for i, lang in enumerate(LANGUAGES):
        strings = [display_text(rows[key][i], lang, fonts[lang], key) for key in keys]
        for value in strings:
            used[lang].update(value)
        lines.append("    {\n" + "".join(f"        {json.dumps(value)},\n" for value in strings) + "    },\n")
    lines.extend(["};\n", dialogue_data(rows, keys, fonts, used), "}\n#endif\n"])
    output = ROOT / "generated/loc_data.h"
    output.parent.mkdir(parents=True, exist_ok=True)
    data = "".join(lines).encode("ascii")
    if not output.is_file() or output.read_bytes() != data:
        output.write_bytes(data)

    # The ending uses the 238 px text box from game_ending.tscn. Wrapping RTL
    # there can create additional initial/final forms at the line boundaries.
    tex3ds = find_tex3ds(find_devkitpro())
    tables, fonts_info = [], []
    for i, lang in enumerate(LANGUAGES):
        if lang in LATIN_LANGUAGES:
            print(f"{lang.upper()}: {len(used[lang].intersection(map(chr, GLYPHS)))} glyphs in the shared atlas")
            fonts_info.append("    {},\n")
            continue
        for row in wrap_localized(rows["endingScroll"][i], lang, fonts[lang], (238,)):
            used[lang].update(row)
        table, width, height = export_loc_font(lang, used[lang], fonts[lang], tex3ds)
        tables.append(table)
        array = f"FONT_{lang.upper()}"
        fonts_info.append(f'    {{ "romfs:/font_{lang}.t3x", {width}, {height}, {array}, '
                          f'sizeof({array}) / sizeof(*{array}) }},\n')
    (ROOT / "generated/loc_fonts.h").write_text(
        "// Generated by tools/make_loc_assets.py.\n" + "".join(tables)
        + "constexpr LocFont LOC_FONTS[] = {\n" + "".join(fonts_info) + "};\n", encoding="ascii")


if __name__ == "__main__":
    main()
