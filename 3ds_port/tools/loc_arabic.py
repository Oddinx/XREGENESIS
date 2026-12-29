"""Shape the catalogue's Arabic letters and resolve its visual line order."""
import unicodedata as ud

MARKS = "\u064b\u064f"
MARK_CODE = 0xE000
FORM_BASE = 0xFB50
FORMS = {}
LIGATURES = {}
for code in range(FORM_BASE, 0xFEFD):
    char = chr(code)
    decomposition = ud.decomposition(char).split()
    if not decomposition or decomposition[0] not in ("<isolated>", "<initial>", "<medial>", "<final>"):
        continue
    base = "".join(chr(int(part, 16)) for part in decomposition[1:])
    form = decomposition[0][1:-1]
    if len(base) == 1:
        FORMS.setdefault(base, {})[form] = char
    elif len(base) == 2 and base[0] == "\u0644" and base[1] in "\u0622\u0623\u0625\u0627":
        LIGATURES.setdefault(base, {})[form] = char


def clusters(text):
    result = []
    for char in text:
        if ud.combining(char) and result:
            result[-1] += char
        else:
            result.append(char)
    return result


def marked(char, marks):
    if not marks:
        return char
    if len(marks) != 1 or marks not in MARKS or ord(char) < FORM_BASE:
        raise ValueError(f"Unsupported Arabic mark sequence: {char + marks!r}")
    return chr(MARK_CODE + (ord(char) - FORM_BASE) * len(MARKS) + MARKS.index(marks))


def unwrap_mark(char):
    index = ord(char) - MARK_CODE
    if 0 <= index < (0xFEFD - FORM_BASE) * len(MARKS):
        return chr(FORM_BASE + index // len(MARKS)), MARKS[index % len(MARKS)]
    return char, ""


def shaped(text):
    letters = clusters(text)
    tokens = []
    i = 0
    while i < len(letters):
        char, marks = letters[i][0], letters[i][1:]
        pair = char + letters[i + 1][0] if i + 1 < len(letters) else ""
        if pair in LIGATURES and not marks:
            tokens.append((char, letters[i + 1][1:], LIGATURES[pair]))
            i += 2
        else:
            tokens.append((char, marks, FORMS.get(char, {})))
            i += 1
    out = []
    for i, (char, marks, forms) in enumerate(tokens):
        before = i > 0 and "initial" in tokens[i - 1][2] and "final" in forms
        after = i + 1 < len(tokens) and "initial" in forms and "final" in tokens[i + 1][2]
        form = "medial" if before and after else "final" if before else "initial" if after else "isolated"
        out.append((marked(forms.get(form, char), marks), ud.bidirectional(char)))
    return out


def visual_line(text):
    """Resolve weak/neutral types and reorder levels for the catalogue's text.

    The source uses ordinary RTL paragraphs, Latin words, numbers and
    punctuation. It has no embedding or isolate controls.
    """
    tokens = shaped(text)
    if not any(kind in ("AL", "R") for _, kind in tokens):
        return text
    if any(kind not in ("AL", "R", "L", "EN", "AN", "ES", "CS", "ET", "ON", "WS") for _, kind in tokens):
        raise ValueError(f"Unsupported bidi class in {text!r}")
    kinds = [kind for _, kind in tokens]
    strong = "R"
    for i, kind in enumerate(kinds):
        if kind in ("AL", "R", "L"):
            strong = kind
        elif kind == "EN" and strong == "AL":
            kinds[i] = "AN"
    kinds = ["R" if kind == "AL" else kind for kind in kinds]
    for i in range(1, len(kinds) - 1):
        left, right = kinds[i - 1], kinds[i + 1]
        if left == right and (kinds[i] == "CS" and left in ("AN", "EN") or kinds[i] == "ES" and left == "EN"):
            kinds[i] = left
    i = 0
    while i < len(kinds):
        if kinds[i] != "ET":
            i += 1
            continue
        end = i + 1
        while end < len(kinds) and kinds[end] == "ET":
            end += 1
        if (i and kinds[i - 1] == "EN") or (end < len(kinds) and kinds[end] == "EN"):
            kinds[i:end] = ["EN"] * (end - i)
        i = end
    strong = "R"
    for i, kind in enumerate(kinds):
        if kind in ("R", "L"):
            strong = kind
        elif kind == "EN" and strong == "L":
            kinds[i] = "L"
    # Resolve paired brackets together so a parenthesized Latin name keeps
    # both brackets even when adjacent Arabic and numeric runs have different levels.
    pairs = dict(zip("([{<", ")]}>"))
    stack = []
    for i, (char, _) in enumerate(tokens):
        if char in pairs:
            stack.append((pairs[char], i))
        elif stack and stack[-1][0] == char:
            _, start = stack.pop()
            enclosed = kinds[start + 1:i]
            if any(kind in ("R", "EN", "AN") for kind in enclosed):
                kinds[start] = kinds[i] = "R"
            elif "L" in enclosed:
                preceding = next((kind for kind in reversed(kinds[:start]) if kind in ("R", "L", "AN", "EN")), "R")
                kinds[start] = kinds[i] = "L" if preceding == "L" else "R"
    levels = [2 if kind in ("EN", "AN", "L") else 1 if kind == "R" else 0 for kind in kinds]
    i = 0
    while i < len(levels):
        if levels[i]:
            i += 1
            continue
        end = i + 1
        while end < len(levels) and not levels[end]:
            end += 1
        # Numbers act as R when resolving surrounding punctuation.
        left = i > 0 and kinds[i - 1] == "L"
        right = end < len(kinds) and kinds[end] == "L"
        levels[i:end] = [2 if left and right else 1] * (end - i)
        i = end
    mirror = str.maketrans("()[]{}<>", ")(][}{><")
    chars = [char.translate(mirror) if level == 1 else char for (char, _), level in zip(tokens, levels)]
    i = 0
    while i < len(chars):
        if levels[i] != 2:
            i += 1
            continue
        end = i + 1
        while end < len(chars) and levels[end] == 2:
            end += 1
        chars[i:end] = reversed(chars[i:end])
        i = end
    return "".join(reversed(chars))
