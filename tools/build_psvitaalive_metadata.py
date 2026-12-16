#!/usr/bin/env python3
"""Build a compact, localized title database from PSVitaAlive catalogs.

The PSVitaAlive commercial catalogs use `d` for region/language availability,
not plot summaries. Those facts are rendered as short bilingual availability
notes. Homebrew `d` fields are actual short descriptions.
"""
import argparse
import csv
import hashlib
import json
import re
import unicodedata
from collections import defaultdict
from pathlib import Path

PLATFORMS = {
    "catalog.json": "HB",
    "catalog_psvita_games.json": "VITA",
    "catalog_psp_games.json": "PSP",
    "catalog_ps1_games.json": "PSONE",
}
PLATFORM_NAMES = {"HB": "Homebrew", "VITA": "Vita", "PSP": "PSP", "PSONE": "PSOne"}
REGIONS = {
    "EU": ("Europe", "Европа"), "EUR": ("Europe", "Европа"),
    "US": ("North America", "Северная Америка"), "USA": ("North America", "Северная Америка"),
    "NA": ("North America", "Северная Америка"), "JP": ("Japan", "Япония"),
    "JPN": ("Japan", "Япония"), "ASIA": ("Asia", "Азия"), "AU": ("Australia", "Австралия"),
    "AUS": ("Australia", "Австралия"), "KR": ("Korea", "Корея"), "KOR": ("Korea", "Корея"),
    "WORLD": ("Worldwide", "Весь мир"),
}
LANGUAGES = {
    "EN": ("English", "английский"), "FR": ("French", "французский"),
    "DE": ("German", "немецкий"), "ES": ("Spanish", "испанский"),
    "IT": ("Italian", "итальянский"), "JA": ("Japanese", "японский"),
    "JP": ("Japanese", "японский"), "KO": ("Korean", "корейский"),
    "ZH": ("Chinese", "китайский"), "PT": ("Portuguese", "португальский"),
    "RU": ("Russian", "русский"),
}
PLATFORM_LABELS = {
    "HB": ("PS Vita", "PS Vita"), "VITA": ("PS Vita", "PS Vita"),
    "PSP": ("PSP", "PSP"), "PSONE": ("PSOne", "PSOne"),
}
# Hand-written summaries for notable ports whose source text only identifies
# the port. Keep these factual and focused on the game itself.
MANUAL_HOMEbrew = {
    "GTA300000": ("Grand Theft Auto III is an open-world action game set in Liberty City. Complete missions, explore the city, and build a criminal empire.", "Grand Theft Auto III — приключенческий экшен с открытым миром в Либерти-Сити. Выполняйте задания, исследуйте город и создавайте криминальную империю."),
    "GTA300001": ("Grand Theft Auto: Vice City is an open-world action game set in a neon-soaked 1980s city. Rise through its criminal underworld.", "Grand Theft Auto: Vice City — экшен с открытым миром в неоновой атмосфере 1980-х. Пройдите путь наверх в преступном мире города."),
    "GTASA0000": ("Grand Theft Auto: San Andreas is an open-world action adventure about CJ's return to Los Santos. Explore the state, take on missions, and shape his story.", "Grand Theft Auto: San Andreas — приключенческий экшен о возвращении Си-Джея в Лос-Сантос. Исследуйте штат, выполняйте задания и влияйте на ход его истории."),
    "GTACW0000": ("Grand Theft Auto: Chinatown Wars is an action adventure following Huang Lee through Liberty City's criminal underworld.", "Grand Theft Auto: Chinatown Wars — приключенческий экшен о Хуан Ли, который оказывается втянут в криминальные разборки Либерти-Сити."),
    "GTURISMO3": ("Gran Turismo 3: A-Spec is a racing simulation with a large roster of cars, licensed circuits, and championship events.", "Gran Turismo 3: A-Spec — гоночный симулятор с большим выбором автомобилей, лицензированными трассами и чемпионатами."),
    "RECVX0001": ("Resident Evil Code: Veronica X follows Claire and Chris Redfield as they fight to survive a viral outbreak and uncover the Ashford family's secrets.", "Resident Evil Code: Veronica X рассказывает о Клэр и Крисе Редфилдах: им предстоит пережить вспышку заражения и раскрыть тайны семьи Эшфорд."),
    "FNHV00001": ("Fear & Hunger is a dark survival RPG set in a hostile dungeon, where scarce supplies and dangerous encounters make every choice matter.", "Fear & Hunger — мрачная ролевая игра на выживание в опасном подземелье, где ресурсы ограничены, а каждое решение может стать последним."),
    "ICOV00001": ("ICO is an atmospheric puzzle adventure about a boy escaping a vast castle while protecting a mysterious girl.", "ICO — атмосферное приключение-головоломка о мальчике, который пытается выбраться из замка и защитить загадочную девушку."),
    "BBVT00002": ("Join SpongeBob and friends in a 3D platform adventure through Bikini Bottom to stop Plankton's robot army.", "Вместе с Губкой Бобом и друзьями исследуйте Бикини-Боттом в трёхмерном платформере и остановите армию роботов Планктона."),
    "RE4GC0001": ("Resident Evil 4 is a survival horror action game in which Leon Kennedy searches for the president's kidnapped daughter in a remote village.", "Resident Evil 4 — экшен-хоррор о Леоне Кеннеди, который отправляется в отдалённую деревню на поиски похищенной дочери президента."),
    "PSVPES10I": ("PES 2010 is a football simulation featuring club and national teams, leagues, tournaments, and tactical match play.", "PES 2010 — футбольный симулятор с клубными и национальными сборными, лигами, турнирами и тактическим управлением матчем."),
    "PSVBRC001": ("Brain Challenge offers quick puzzles and exercises across memory, logic, math, and observation.", "Brain Challenge предлагает короткие задания на память, логику, математику и внимательность."),
    "PSVGRT001": ("Guitar Rock Tour is a rhythm game where you play guitar and drums along with rock tracks on tour stages.", "Guitar Rock Tour — музыкальная ритм-игра: исполняйте партии гитары и ударных под рок-композиции на концертных площадках."),
    "SILHIL003": ("Silent Hill 3 follows Heather Mason through a nightmarish town as she uncovers the truth behind her past.", "Silent Hill 3 рассказывает о Хизер Мейсон, которая проходит через кошмарный город и раскрывает тайну своего прошлого."),
    "DMC300001": ("Devil May Cry 3: Special Edition is a stylish action game about demon hunter Dante, with fast combat, weapons, and upgradeable fighting styles.", "Devil May Cry 3: Special Edition — стильный экшен о охотнике на демонов Данте с быстрыми боями, оружием и развиваемыми боевыми стилями."),
    "RXGT00006": ("Naruto Shippuden: Ultimate Ninja Storm 2 is a 3D fighting game with cinematic battles and a story campaign based on the anime.", "Naruto Shippuden: Ultimate Ninja Storm 2 — трёхмерный файтинг с зрелищными боями и сюжетной кампанией по мотивам аниме."),
    "PCOLN0010": ("Pokémon Colosseum is a turn-based RPG set in Orre, where you battle with Pokémon and rescue Shadow Pokémon from their corrupted state.", "Pokémon Colosseum — ролевая игра с пошаговыми сражениями в регионе Орре. Находите покемонов Тени и освобождайте их от искажения."),
    "HKVT12222": ("Hollow Knight is a hand-drawn action adventure through a vast underground kingdom, with precise combat, exploration, and hidden paths.", "Hollow Knight — нарисованное вручную приключение в огромном подземном королевстве с точными боями, исследованием и тайными путями."),
    "SSEC06000": ("60 Seconds! is a dark comedy survival game about gathering supplies before a disaster and keeping a family alive in a shelter.", "60 Seconds! — чёрная комедия о выживании: соберите припасы перед катастрофой и помогите семье продержаться в убежище."),
    "DTWO00001": ("Diablo II: Lord of Destruction is an action RPG about battling demonic forces, collecting gear, and developing a hero across a dark fantasy world.", "Diablo II: Lord of Destruction — ролевая игра в жанре экшен о битвах с демонами, поиске снаряжения и развитии героя в мрачном фэнтезийном мире."),
    "SILH00004": ("Silent Hill 4: The Room is a survival horror story about Henry Townshend, trapped in his apartment and connected to a series of supernatural worlds.", "Silent Hill 4: The Room — хоррор о Генри Таунсенде, запертом в квартире и связанном с чередой сверхъестественных миров."),
    "VLTR00001": ("Balatro is a poker-inspired roguelike deckbuilder. Combine poker hands with jokers and upgrades to build powerful scoring strategies.", "Balatro — карточный рогалик с покерными комбинациями. Сочетайте руки, джокеров и улучшения, чтобы набирать всё больше очков."),
    "SUSU01010": ("Subway Surfers is an endless runner: dodge trains, collect coins, and use boards and power-ups to escape the inspector.", "Subway Surfers — бесконечный раннер: уворачивайтесь от поездов, собирайте монеты и используйте доски и бонусы, убегая от инспектора."),
    "CCRV00001": ("Castle Crashers is a cooperative 2D beat 'em up where knights fight through colorful levels, rescue princesses, and upgrade their skills.", "Castle Crashers — кооперативный двумерный beat ’em up: рыцари сражаются на ярких уровнях, спасают принцесс и развивают навыки."),
    "ACGC00001": ("Animal Crossing is a relaxed life simulation about settling into a village, furnishing a home, and spending time with animal neighbors.", "Animal Crossing — спокойный симулятор жизни: обустраивайте дом, живите в деревне и общайтесь с соседями-животными."),
    "JAVITA001": ("Star Wars Jedi Knight: Jedi Academy is an action game with lightsaber combat and Force powers, set during a young Jedi's training.", "Star Wars Jedi Knight: Jedi Academy — экшен со световым мечом и Силой о юном джедае, проходящем обучение."),
    "JK2VITA01": ("Star Wars Jedi Knight II: Jedi Outcast is a first-person action adventure following Kyle Katarn as he confronts a new threat to the Jedi.", "Star Wars Jedi Knight II: Jedi Outcast — приключенческий экшен от первого лица о Кайле Катарне, который противостоит новой угрозе джедаям."),
    "DERA00002": ("Death Rally is an overhead combat racer where you race for prize money, upgrade your car, and use weapons against rivals.", "Death Rally — аркадная гонка с видом сверху: выигрывайте заезды, улучшайте машину и применяйте оружие против соперников."),
    "MCSM00001": ("Minecraft: Story Mode is a choice-driven episodic adventure following Jesse and friends on a journey through the Minecraft world.", "Minecraft: Story Mode — эпизодическое приключение о Джесси и друзьях в мире Minecraft, где решения влияют на ход истории."),
    "SUPERTUX1": ("SuperTux Classic is a 2D platform game starring Tux. Run, jump, and explore levels to rescue Penny.", "SuperTux Classic — двумерный платформер с Туксом: бегайте, прыгайте и проходите уровни, чтобы спасти Пенни."),
    "MCPE00000": ("Minecraft: Pocket Edition is a mobile edition of Minecraft focused on building, crafting, and survival in a block-based world.", "Minecraft: Pocket Edition — мобильная версия Minecraft о строительстве, создании предметов и выживании в блочном мире."),
    "E2DV00001": ("Earn to Die is a side-scrolling driving game: cross zombie-infested terrain, earn cash, and upgrade a vehicle to reach safety.", "Earn to Die — боковая гонка через территории с зомби: зарабатывайте деньги и улучшайте машину, чтобы добраться до безопасного места."),
    "CWRS00001": ("Card Wars is a turn-based card battler based on Adventure Time, where decks of creatures and spells face off across lanes.", "Card Wars — пошаговая карточная стратегия по мотивам Adventure Time: сражайтесь существами и заклинаниями на игровых дорожках."),
    "UNRL00001": ("Unreal is a first-person shooter set on the alien world of Na Pali, where a crash-landed prisoner fights hostile forces and searches for a way out.", "Unreal — шутер от первого лица на планете На-Пали: потерпевший крушение пленник сражается с врагами и ищет путь домой."),
    "SMBV00001": ("Super Mario Bros. is a classic side-scrolling platform game: guide Mario through levels, avoid hazards, and rescue the princess.", "Super Mario Bros. — классический платформер с боковой прокруткой: проведите Марио через уровни, избегайте опасностей и спасите принцессу."),
    "ACRODEA00": ("Devil May Cry 4: Refrain is a mobile action spin-off featuring stylized combat and characters from the Devil May Cry series.", "Devil May Cry 4: Refrain — мобильный экшен-спин-офф со зрелищными боями и персонажами серии Devil May Cry."),
    "CHEX00001": ("Chex Quest is a family-friendly first-person shooter in which the Chex Warrior rescues cereal citizens from slimy Flemoids.", "Chex Quest — семейный шутер от первого лица: Воин Чекса спасает жителей планеты от слизистых флемоидов."),
    "EVS000010": ("Everlasting Summer is a visual novel about Semyon, who wakes up at a Soviet summer camp after falling asleep on a winter bus.", "«Бесконечное лето» — визуальная новелла о Семёне, который после сна в зимнем автобусе просыпается в советском пионерлагере."),
    "MANIA0001": ("Sonic Mania is a fast 2D platform game starring Sonic and friends, with classic zones, new routes, and boss encounters.", "Sonic Mania — быстрый двумерный платформер о Сонике и его друзьях с классическими зонами, новыми маршрутами и битвами с боссами."),
    "OPRCT0002": ("OpenRCT2 is an open-source theme park management game based on RollerCoaster Tycoon 2. Design rides, build a park, and keep guests happy.", "OpenRCT2 — открытая игра об управлении парком по мотивам RollerCoaster Tycoon 2. Стройте аттракционы и поддерживайте довольство посетителей."),
    "UNSI22233": ("Unsighted is an action adventure with exploration and combat in a world where time is limited for the androids around you.", "Unsighted — приключенческий экшен с исследованием и боями в мире, где время для окружающих вас андроидов ограничено."),
    "FOUT00001": ("Fallout is a classic post-apocalyptic RPG. Explore the wasteland, meet its communities, and make choices that shape your journey.", "Fallout — классическая постапокалиптическая ролевая игра. Исследуйте пустошь, знакомьтесь с её жителями и выбирайте свой путь."),
    "FOUT00002": ("Fallout 2 is a post-apocalyptic RPG about a tribal hero searching the wasteland for a device that can save their village.", "Fallout 2 — постапокалиптическая ролевая игра о герое из племени, который ищет в пустоши устройство для спасения своей деревни."),
    "BLPM12345": ("Blasphemous is a challenging action platformer set in a dark, grotesque world, combining exploration with deliberate melee combat.", "Blasphemous — сложный экшен-платформер в мрачном гротескном мире, сочетающий исследование и размеренные бои."),
    "DOKU41220": ("Cave Story is a retro-style action platform adventure. Explore a cavern, meet its inhabitants, and uncover the story of a small underground world.", "Cave Story — приключенческий платформер в ретро-стиле. Исследуйте пещеру, знакомьтесь с её обитателями и раскройте тайну подземного мира."),
    "RNPYDDLC1": ("Doki Doki Literature Club! is a psychological visual novel about joining a school literature club. Its story takes unexpected turns.", "Doki Doki Literature Club! — психологическая визуальная новелла о школьном литературном клубе, история которого принимает неожиданный оборот."),
    "MAXP00000": ("Max Payne is a noir action shooter following a former detective seeking revenge after his family is murdered and he is framed for a crime.", "Max Payne — нуарный экшен о бывшем детективе, который мстит за убийство семьи и пытается оправдаться после ложного обвинения."),
    "SOCD00001": ("Sonic CD is a fast platform adventure in which Sonic races through time to stop Dr. Eggman and save Little Planet.", "Sonic CD — скоростной платформер, где Соник путешествует во времени, чтобы остановить доктора Роботника и спасти Маленькую планету."),
    "GEOMETRYD": ("Geometry Dash is a rhythm-based platform game built around precise jumps, hazards, and music-synchronized levels.", "Geometry Dash — ритм-платформер, в котором нужно точно прыгать через препятствия под музыку."),
    "BPGS20201": ("Bad Piggies is a physics puzzle game about building contraptions to help the pigs reach each level's goal.", "Bad Piggies — физическая головоломка: собирайте необычные устройства и помогайте свинкам добраться до цели."),
    "A3A400001": ("Cookie Clicker is an incremental game about baking cookies, buying upgrades, and automating production to grow your total.", "Cookie Clicker — игра-кликер о выпечке печенья: покупайте улучшения и автоматизируйте производство, чтобы наращивать результат."),
    "AOWV00001": ("Age of War is a strategy game where you defend a base, deploy units and turrets, and advance through different historical ages.", "Age of War — стратегия об обороне базы: размещайте бойцов и турели, развивайтесь и переходите между историческими эпохами."),
}
MANUAL_TITLES = {
    "GTA300000": "Grand Theft Auto III",
    "GTA300001": "Grand Theft Auto: Vice City",
    "GTASA0000": "Grand Theft Auto: San Andreas",
    "GTACW0000": "Grand Theft Auto: Chinatown Wars",
}
TECH_TAGS = re.compile(
    r"^(?:license|ps\s?one\s+classic|psx|ps3|for\s+ps3|"
    r"(?:us|usa|eu|eur|europe|japan|jp|jpn|asia|australia|kor|korean|"
    r"english|french|german|spanish|italian|japanese|russian)\s+store|"
    r"(?:french|german|korean|japanese|english|russian)(?:\s+only)?|"
    r"minis|demo|req\.?\s*ofw.*|(?:3\.)\d+(?:\+!)?)$",
    re.IGNORECASE,
)
FW_BRACKET = re.compile(r"\s*[\[(]\s*(?:3\.\d+(?:\+!)?|req\.?\s*ofw[^\])]*|ps\s?vita\s*only)\s*[\])]", re.I)
PLATFORM_SUFFIX = re.compile(
    r"\s*(?:[-–—:]\s*)?(?:(?:native\s+)?(?:ps\s*)?vita\s+)?"
    r"(?:port(?:ed)?(?:\s+game)?|homebrew\s+port|for\s+ps\s*vita(?:\s*/\s*pstv)?|"
    r"on\s+ps\s*vita(?:\s*/\s*pstv)?|ps\s*vita(?:\s*/\s*pstv)?|pstv|vita)\s*$",
    re.I,
)
PORT_PREFIX = re.compile(r"^(?:(?:unofficial|native|homebrew)\s+)?port\s+of\s+", re.I)
REGION_MARKS = re.compile(r"\s*[™®©]+\s*")


def normalize_title(value, platform):
    title = unicodedata.normalize("NFKC", " ".join(str(value or "").split()))
    title = REGION_MARKS.sub("", title).strip()
    title = FW_BRACKET.sub("", title)
    kept = []
    for match in re.finditer(r"\([^()]*\)|\[[^\[\]]*\]", title):
        inner = match.group(0)[1:-1].strip()
        if TECH_TAGS.fullmatch(inner):
            title = title[:match.start()] + " " + title[match.end():]
            break
    # Remove every remaining standalone technical group, right to left.
    for match in reversed(list(re.finditer(r"\([^()]*\)|\[[^\[\]]*\]", title))):
        if TECH_TAGS.fullmatch(match.group(0)[1:-1].strip()):
            title = title[:match.start()] + title[match.end():]
    title = " ".join(title.split()).strip(" -–—:")
    if platform == "HB":
        title = PORT_PREFIX.sub("", title)
        title = PLATFORM_SUFFIX.sub("", title)
        title = re.sub(r"\s+for\s+(?:the\s+)?(?:playstation\s*)?vita(?:\s*/\s*pstv)?\s*$", "", title, flags=re.I)
        title = re.sub(r"\s+(?:ps\s*)?vita\s+port\s*$", "", title, flags=re.I)
        title = re.sub(r"\s+vita\s*$", "", title, flags=re.I)
    title = " ".join(title.split()).strip(" -–—:")
    # Normalize accidental all-caps labels while preserving short acronyms.
    letters = [c for c in title if c.isalpha()]
    if len(letters) >= 5 and sum(c.isupper() for c in letters) / len(letters) > 0.82:
        title = title.title()
        for a, b in (("Gta", "GTA"), ("Psp", "PSP"), ("Psvita", "PS Vita"), ("Pstv", "PSTV"), ("Rpg", "RPG"), ("Fps", "FPS"), ("Dlc", "DLC"), ("Umd", "UMD"), ("Usb", "USB")):
            title = re.sub(rf"\b{a}\b", b, title)
    return title


def short_text(value, limit=220):
    text = str(value or "").replace("**", "").replace("*", "")
    text = text.replace("⁇", '"')
    text = re.sub(r"\s*-\s*PsVitaAlive\s*-\s*$", "", text, flags=re.I)
    text = re.split(r"\bNote:\s+this download is hosted\b", text, flags=re.I)[0]
    text = " ".join(text.split())
    if len(text) <= limit:
        return text
    first = re.split(r"(?<=[.!?])\s+", text, maxsplit=1)[0]
    if 40 <= len(first) <= limit:
        return first
    cut = text.rfind(" ", 0, limit - 1)
    return text[:cut if cut > 80 else limit - 1].rstrip(" ,;:-") + "…"


def homebrew_summary(value, title):
    text = short_text(value, 1000)
    # PSVitaAlive often prefixes a real synopsis with a sentence that only
    # announces a port. Use the following factual sentence as the summary.
    match = re.match(r"^(?:(?:unofficial|native|homebrew)\s+)?port\s+of\s+.+?\.\s+(.+)$", text, re.I)
    if match and len(match.group(1)) >= 32:
        text = match.group(1)
    # Drop Vita-specific implementation notes from an otherwise useful line.
    text = re.sub(r"\s*(?:Toolchain:|Based on the .*?(?:renderer|engine)\.|-\s*PsVitaAlive\s*-).*$", "", text, flags=re.I)
    if text and re.match(r"^(?:native\s+)?(?:ps\s*)?vita\s+port\b", text, re.I):
        text = re.sub(r"^(?:native\s+)?(?:ps\s*)?vita\s+port\s+(?:of\s+)?", "", text, flags=re.I)
    return short_text(text or ("A homebrew game or application for PS Vita: " + title + "."))


def source_language(text):
    if any("\u0400" <= c <= "\u052f" for c in text):
        return "ru"
    if any("\u3040" <= c <= "\u30ff" or "\u4e00" <= c <= "\u9fff" for c in text):
        return "other"
    return "en"


def translation_key(src, dst, text):
    return hashlib.sha256((src + "\0" + dst + "\0" + text).encode("utf-8")).hexdigest()


def availability(raw, platform):
    raw = " ".join(str(raw or "").split())
    if not raw:
        en, ru = PLATFORM_LABELS[platform]
        return f"Game for {en}.", f"Игра для {ru}."
    first, sep, rest = raw.partition("|")
    regions = []
    for token in re.split(r"[·,;/]+", first.strip()):
        code = token.strip().upper()
        if code in REGIONS and REGIONS[code] not in regions:
            regions.append(REGIONS[code])
    if not regions:
        codes = re.findall(r"\b[A-Z]{2,5}\b", first.upper())
        regions = [REGIONS[c] for c in codes if c in REGIONS]
    unique = []
    for region in regions:
        if region not in unique:
            unique.append(region)
    if unique:
        en_regions = ", ".join(x[0] for x in unique)
        ru_regions = ", ".join(x[1] for x in unique)
        en = f"Regional release: {en_regions}."
        ru = f"Региональные версии: {ru_regions}."
    else:
        en_platform, ru_platform = PLATFORM_LABELS[platform]
        en, ru = f"Game for {en_platform}.", f"Игра для {ru_platform}."
    if sep and rest.strip():
        langs = []
        for code in re.findall(r"\b[A-Z]{2}\b", rest.upper()):
            if code in LANGUAGES and LANGUAGES[code] not in langs:
                langs.append(LANGUAGES[code])
        if langs:
            en += " Languages: " + ", ".join(x[0] for x in langs) + "."
            ru += " Языки: " + ", ".join(x[1] for x in langs) + "."
    return en, ru


def title_score(title):
    score = min(len(title), 90)
    if title.isupper():
        score -= 12
    if re.search(r"\b(?:review|entitlement|prologue|demo|license)\b", title, re.I):
        score -= 8
    if re.search(r"\b(?:port|ps vita|pstv)\b", title, re.I):
        score -= 4
    return score


def add_candidate(rows, conflicts, tid, platform, name, en, ru, source, version):
    tid = str(tid or "").strip().upper()
    if not re.fullmatch(r"[A-Z0-9]{9}", tid):
        return
    title = normalize_title(name, platform)
    if not title:
        return
    key = (tid, platform)
    row = rows.setdefault(key, {"title": "", "en": "", "ru": "", "source": source, "version": ""})
    if version and not row["version"]:
        row["version"] = " ".join(str(version).split())
    if row["title"] and row["title"] != title:
        conflicts[key].add(row["title"])
        conflicts[key].add(title)
        if title_score(title) > title_score(row["title"]):
            row["title"] = title
    else:
        row["title"] = title
    if en and (not row["en"] or len(en) > len(row["en"])):
        row["en"] = en
    if ru and (not row["ru"] or len(ru) > len(row["ru"])):
        row["ru"] = ru
    if source not in row["source"].split("+"):
        row["source"] += "+" + source


def load_translations(path):
    result = {}
    if not path or not Path(path).exists():
        return result
    with Path(path).open(encoding="utf-8", newline="") as f:
        for key, text in csv.reader(f, delimiter="\t"):
            if key and text:
                result[key] = text
    return result


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--source-dir", default="data/source/psvitaalive")
    p.add_argument("--vita-catalog", default="data/vita_catalog.tsv")
    p.add_argument("--translations", default="data/psvitaalive_translations.tsv")
    p.add_argument("--manual-descriptions", default="data/psvitaalive_manual_descriptions.tsv")
    p.add_argument("--queue", default="data/psvitaalive_translation_queue.tsv")
    p.add_argument("--output", default="data/psvitaalive_metadata.tsv")
    p.add_argument("--conflicts", default="data/psvitaalive_title_conflicts.tsv")
    args = p.parse_args()
    src = Path(args.source_dir)
    translations = load_translations(args.translations)
    manual_descriptions = {}
    manual_path = Path(args.manual_descriptions)
    if manual_path.exists():
        with manual_path.open(encoding="utf-8", newline="") as f:
            for tid, en, ru in csv.reader(f, delimiter="\t"):
                if tid and not tid.startswith("#"):
                    manual_descriptions[tid.upper()] = (en, ru)
    pending = {}
    rows = {}
    conflicts = defaultdict(set)

    vita_desc = {}
    vita_path = Path(args.vita_catalog)
    if vita_path.exists():
        for line in vita_path.read_text(encoding="utf-8").splitlines():
            cols = line.split("\t")
            if len(cols) >= 3 and cols[2].strip():
                vita_desc[cols[0].upper()] = short_text(cols[2])

    def localized(text):
        text = short_text(text)
        if not text:
            return "", ""
        lang = source_language(text)
        if lang == "other":
            return text, ""
        src_lang, dst_lang = (lang, "ru") if lang == "en" else ("ru", "en")
        key = translation_key(src_lang, dst_lang, text)
        translated = translations.get(key, "")
        if not translated:
            pending[key] = (src_lang, dst_lang, text)
        return (text, translated) if lang == "en" else (translated, text)

    for filename, platform in PLATFORMS.items():
        entries = json.loads((src / filename).read_text(encoding="utf-8"))
        for item in entries:
            name = item.get("n") or ""
            if platform == "HB":
                ids = [item.get("tid")]
                tid = str(item.get("tid") or "").upper()
                if tid in MANUAL_TITLES:
                    name = MANUAL_TITLES[tid]
                d = short_text(item.get("d") or "", 500)
                ld = short_text(item.get("ld") or "", 1000)
                # Prefer the long description when the short field merely says
                # that this is a Vita port, or when ld adds real gameplay/app detail.
                d_is_port_stub = bool(re.search(r"\b(?:port|ported)\b", d, re.I)) and len(d) < 145
                ld_is_better = ld and (len(ld) > len(d) + 35 or d_is_port_stub)
                desc = homebrew_summary(ld if ld_is_better else (d or ld), normalize_title(name, "HB"))
                if tid in manual_descriptions:
                    en, ru = manual_descriptions[tid]
                elif tid in MANUAL_HOMEbrew:
                    en, ru = MANUAL_HOMEbrew[tid]
                else:
                    en, ru = localized(desc)
            else:
                raw_availability = item.get("d") or ""
                en, ru = availability(raw_availability, platform)
                tids = item.get("tids")
                ids = list(tids.values()) if isinstance(tids, dict) else []
            version = item.get("v") or ""
            for tid in ids:
                desc_en, desc_ru = en, ru
                if platform == "VITA" and str(tid or "").upper() in vita_desc:
                    desc_en, desc_ru = localized(vita_desc[str(tid).upper()])
                    if not desc_en and not desc_ru:
                        desc_en, desc_ru = en, ru
                add_candidate(rows, conflicts, tid, platform, name, desc_en, desc_ru, "PSVitaAlive", version)

    queue_path = Path(args.queue)
    queue_path.parent.mkdir(parents=True, exist_ok=True)
    with queue_path.open("w", encoding="utf-8", newline="") as f:
        w = csv.writer(f, delimiter="\t", lineterminator="\n")
        for key, (src_lang, dst_lang, text) in sorted(pending.items()):
            w.writerow([key, src_lang, dst_lang, text])

    out = Path(args.output); out.parent.mkdir(parents=True, exist_ok=True)
    with out.open("w", encoding="utf-8", newline="") as f:
        w = csv.writer(f, delimiter="\t", lineterminator="\n")
        for (tid, platform), row in sorted(rows.items()):
            w.writerow([tid, platform, row["title"], row["en"], row["ru"], row["source"], row["version"]])
    conflict_path = Path(args.conflicts)
    with conflict_path.open("w", encoding="utf-8", newline="") as f:
        w = csv.writer(f, delimiter="\t", lineterminator="\n")
        for (tid, platform), names in sorted(conflicts.items()):
            w.writerow([tid, platform, " | ".join(sorted(names))])
    print(f"{len(rows)} Title ID/platform rows; {sum(bool(r['en'] or r['ru']) for r in rows.values())} with a description")
    print(f"{len(pending)} translations pending; queue: {queue_path}")
    print(f"{len(conflicts)} ambiguous ID/platform pairs recorded in {conflict_path}")
    shallow = []
    for filename, platform in PLATFORMS.items():
        if platform != "HB":
            continue
        for item in json.loads((src / filename).read_text(encoding="utf-8")):
            tid = str(item.get("tid") or "").upper()
            if tid in MANUAL_HOMEbrew or tid in manual_descriptions:
                continue
            d = short_text(item.get("d") or "", 500)
            ld = short_text(item.get("ld") or "", 1000)
            d_is_port_stub = bool(re.search(r"\b(?:port|ported)\b", d, re.I)) and len(d) < 145
            text = homebrew_summary(ld if ld and (len(ld) > len(d) + 35 or d_is_port_stub) else (d or ld), normalize_title(item.get("n"), "HB"))
            if not text or re.fullmatch(r"(?:unofficial\s+)?(?:native\s+)?(?:homebrew\s+)?port(?:\s+of\s+.+)?(?:\s+for\s+(?:ps\s*)?vita)?[.! ]*", text, re.I) or len(text) < 32:
                shallow.append([tid, normalize_title(item.get("n"), "HB"), text])
    review_path = Path("data/psvitaalive_manual_review.tsv")
    with review_path.open("w", encoding="utf-8", newline="") as f:
        w = csv.writer(f, delimiter="\t", lineterminator="\n")
        w.writerow(["Title ID", "Title", "Source description to review"])
        w.writerows(shallow)
    print(f"{len(shallow)} Homebrew descriptions flagged for manual review: {review_path}")


if __name__ == "__main__":
    main()
