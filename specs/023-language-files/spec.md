# Feature Specification: Language Files

**Feature Branch**: `023-language-files`

**Created**: 2026-12-19

**Status**: Draft

**Input**: User description: "Criar uma nova spec para que ele tenha uma pasta languagens dentro de resources que pode ter vários arquivos json com as linguagens. Pode ter um pt.json, en.json ch.json. Dai ele lê todos e listas as linagaguens disponiveis. Os arquivos seguiriam o padrão que eu já uso de chave e valor, mas agora em json. No arquivo no topo teria o nome da linguagem e o nome da fonte que deve ser usada com ele. No integrated magic skse menu vai ter na aba geral uma opção para escolher a linguagem do mod. Ela vai listar todos os arquivos json que estiverem nessa pasta mostrando o nome que a propria linguagem da a si mesma"

## Context

Today the mod's text (settings menu, tooltips, confirmations, atlas group and icon names) comes from one file,
`SKSE/Plugins/IntegratedMagic_Strings.txt`, in a `key=value` format. Changing the language means replacing that file,
by hand or with a mod manager override, and then editing the font settings in `styles.ini` by hand
(`[Font] Path` and a character set option such as `RangeChineseSimplified`). The Simplified Chinese translation
ported in spec 022 ships as an optional replacement file for that reason.

This feature replaces the single file with a folder of language files that the player chooses from inside the game.

## Clarifications

### Session 2026-12-19

- Q: Must the language's font also apply to the settings menu, drawn by the SKSE Menu Framework with its own font? →
  A: Yes: the HUD, the slot popup and the mod's own settings page use the language's font. The plan researches how the
  framework allows it; if it cannot, the page keeps the framework's font and the HUD and popup still use the language's
  font (FR-011a). Plan research R1 found that the page can use only a font the framework loaded itself (from
  `SKSE/Plugins/Fonts/`), with the framework's own glyph languages, so FR-011a, FR-013 and SC-007 were updated.
- Q: What happens to the old `IntegratedMagic_Strings.txt`? → A: It is no longer read. A conversion script ships so a
  custom translation can be turned into a language file.
- Q: Is a Portuguese translation (`pt.json`) written in this feature? → A: Yes: every text of `en.json` is translated
  to Portuguese and shipped.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Choose the mod's language in game (Priority: P1)

A player opens the Integrated Magic page of the SKSE menu, goes to the General tab and sees a "Language" option. It
lists every language file found in the mod's languages folder, each shown by the name the language gives itself
("English", "简体中文", "Português"). The player picks one and the mod's text changes to that language at once, with no
game restart and no file to copy. The choice is remembered on the next game launch.

**Why this priority**: it is the feature: switching languages without replacing files.

**Independent Test**: with `en.json` and a second language file in the folder, open the General tab, pick the second
language: every translated text of the page changes at once; restart the game: the second language is still active.

**Acceptance Scenarios**:

1. **Given** the folder holds `en.json` and `zh.json`, **When** the player opens the General tab, **Then** the
   language option lists "English" and "简体中文" (the names written in those files), and marks the active one.
2. **Given** English is active, **When** the player picks "简体中文", **Then** the menu's text is shown from `zh.json`
   from the next frame on, with no restart.
3. **Given** the player picked "简体中文" and quit, **When** the game starts again, **Then** the mod's text is in
   Simplified Chinese from the start.
4. **Given** the active language file has no text for a key, **When** that text is shown, **Then** the built-in English
   text is shown for it.

---

### User Story 2 - The language brings its own font (Priority: P1)

A language file names the font its text needs. When the player picks that language, the mod's own drawing (HUD, slot
popup, spell names) and the mod's settings page use that font, with the characters the language's text uses, so
Chinese text does not show as "?" or boxes. The player no longer edits `styles.ini` to change the font path or turn on a character set.

**Why this priority**: without the font, a language whose script the default font lacks is unreadable, which makes
User Story 1 useless for Chinese, the one translation that exists today.

**Independent Test**: put a font with Chinese characters in the mod's fonts folder, name it in `zh.json`, pick
"简体中文" with `[Font] RangeChineseSimplified = false`: the HUD's Chinese text (for example atlas icon names in the
popup, a translated label) shows without missing-character marks.

**Acceptance Scenarios**:

1. **Given** `zh.json` names a font that exists in the SKSE fonts folder, **When** the player picks it, **Then** the
   HUD and the popup draw their text with that font and every character used by the `zh.json` texts is available; the
   mod's settings page uses that font too, and shows the Chinese characters when the SKSE Menu Framework's Chinese
   glyph language is on (research R1).
2. **Given** the framework's Chinese glyph language is off, **When** Chinese is active, **Then** the General tab shows a
   notice in plain English telling the player to turn it on in the framework's settings.
3. **Given** a language with a font is active, **When** the player opens another mod's page in the SKSE menu, **Then**
   that page keeps the framework's font (the language's font never leaks outside the mod's page).
4. **Given** a language file names no font, **When** it is picked, **Then** the font from `styles.ini` `[Font] Path`
   is used, as today.
5. **Given** a language file names a font that does not exist, **When** it is picked, **Then** the mod falls back to
   the `[Font] Path` font, then to the bundled font, logs a warning naming the missing font, and keeps working.
6. **Given** the player switches from Chinese back to English, **When** the switch applies, **Then** the HUD returns
   to the English language's font and its size in memory returns to what English alone needs.

---

### User Story 3 - Add a language by dropping a file (Priority: P2)

A translator copies `en.json` to `pt.json`, writes "Português" as its name, translates the values and drops the file in
the languages folder. On the next game launch "Português" appears in the list. No change to the mod is needed.

**Why this priority**: it is how new translations reach players; the existing Chinese translation is the first case.

**Independent Test**: add a copy of `en.json` named `test.json` with the name "Test" and one changed value; launch the
game: "Test" is in the list and, when picked, the changed value shows.

**Acceptance Scenarios**:

1. **Given** a new valid language file in the folder, **When** the game starts, **Then** it is listed.
2. **Given** a file in the folder is not valid (broken syntax, not a language file), **When** the game starts, **Then**
   it is not listed and the log names the file and the reason; every other file is still listed.
3. **Given** a file gives no name for itself, **When** the list is shown, **Then** the entry uses the file's name
   without extension.

---

### User Story 4 - Existing translations keep working (Priority: P3)

The English text and the Simplified Chinese translation of spec 022 are shipped as language files in the new folder,
with a new Portuguese translation, so nothing is lost by the change and Portuguese players get their language. The old
`IntegratedMagic_Strings.txt` is no longer read; a player with a custom translation converts it with the shipped
conversion script.

**Why this priority**: compatibility with the files that exist today; lower than the new flow because only players
with a custom strings file are affected.

**Independent Test**: fresh install: English is active and the menu matches the text of 1.7.2 / spec 022; picking
"简体中文" shows the spec 022 Chinese translation; picking "Português" shows every text in Portuguese.

**Acceptance Scenarios**:

1. **Given** a fresh install with no language chosen, **When** the game starts, **Then** English is active.
2. **Given** the shipped files, **When** the Chinese language is picked, **Then** every text the spec 022 Chinese file
   translated is shown translated.
3. **Given** the shipped files, **When** "Português" is picked, **Then** every text of the menu, tooltips and
   confirmations is shown in Portuguese (no English left except names that are not translated: key names such as
   `Shift` or `LT`, and atlas icon names, which have no English text either and show their raw names).
4. **Given** an old `IntegratedMagic_Strings.txt` is still installed, **When** the game starts, **Then** it is not read,
   and an always-on log line says it is ignored and names the conversion script.
5. **Given** a custom `key=value` strings file, **When** the translator runs the conversion script on it, **Then** the
   result is a valid language file with the same texts, which the mod lists at the next launch.

---

### Edge Cases

- **The chosen language's file is gone** (deleted, renamed or broken): English is used, a warning is logged, and the
  saved choice is kept, so restoring the file restores the language. The list marks English as active.
- **No valid language file at all**: the mod shows its built-in English text; the option lists only "English
  (built-in)".
- **Two files give themselves the same name**: both are listed; each entry also shows its file name so the player can
  tell them apart.
- **A language name the current font cannot draw** (for example "简体中文" while English is active): each entry also
  shows its file name in plain letters, so it can always be identified.
- **A switch while a hotkey capture, a confirmation or a range picker is open**: the open item keeps working and shows
  the new language's text from the next frame.
- **A very large language file or many files**: reading the folder at game start stays within the start-up budget
  (SC-004); nothing is read again while playing.
- **An old `IntegratedMagic_Strings.txt` left installed** (for example by a mod manager override made for spec 022):
  it is ignored with one always-on log line; it changes nothing.
- **The framework cannot give the mod's page its own font** (font not loaded by the framework, or its glyph language
  lacks the script): the page keeps what the framework can draw, the HUD and popup still follow the language, and the
  General tab shows the FR-011a notice.
- **The SKSE menu's own entry name** ("Integrated Magic", key `SectionName`) follows the language from the next game
  launch at the latest.
- **A preset import** (spec 022) never changes the language, and a language switch never changes a preset.
- **Keys with formatting slots** (`{}` placeholders, `##` IDs): a translation that drops or adds placeholders must not
  crash the menu; the text is shown as written.

## Requirements *(mandatory)*

### Functional Requirements

**Language files**

- **FR-001**: The mod MUST read its text from a languages folder inside its resources folder
  (`SKSE/Plugins/IntegratedMagics/resources/languages/`), holding any number of language files, one language per file.
- **FR-002**: Each language file MUST hold, at its top, the language's name as the language writes it, and MAY name
  the font its text needs; the rest of the file holds the texts as key / value pairs, using the same keys as the
  current strings file.
- **FR-003**: The folder MUST be read once at game start. Every valid file is a listed language; a file that cannot be
  read or is not a language file MUST be skipped with a warning naming the file and the reason (always logged).
- **FR-004**: Language files MUST be read as UTF-8. The same escapes as today (`\n` line break, `\t` tab) MUST keep
  working in values.
- **FR-005**: A key missing from the active language MUST show the built-in English text, as a missing key does today.

**Choosing a language**

- **FR-006**: The General tab of the mod's SKSE menu page MUST offer a language option listing every listed language by
  its own name, with the file name as a secondary label, and marking the active one.
- **FR-007**: Picking a language MUST change the mod's text from the next frame, with no restart.
- **FR-008**: The choice MUST be saved in the mod's settings and restored at the next game start. The saved value
  identifies the language by its file name.
- **FR-009**: With no saved choice, English MUST be active (the `en` file, else the built-in English text).
- **FR-010**: When the saved language is not available at start, English MUST be used, a warning logged, and the
  saved choice kept unchanged until the player picks another language.

**Fonts**

- **FR-011**: When the active language names a font, the mod's own drawing (HUD, slot popup, spell names) and the
  mod's settings page in the SKSE menu MUST use that font; when it names none, the HUD and popup MUST use the
  `styles.ini` `[Font] Path` font as today and the page MUST keep the framework's font.
- **FR-011a**: The language's font MUST apply only inside the mod's own page; every other page and window of the SKSE
  menu MUST keep the framework's font. When the framework has not loaded the language's font, or the font it loaded
  lacks the language's characters (its glyph language is off), the page MUST keep drawing (never a broken menu), the
  HUD and popup MUST still follow FR-011, and the General tab MUST show a notice, in plain English so it is always
  readable, naming the framework setting to turn on.
- **FR-012**: The font MUST include every character the active language's texts use, without the player turning on a
  character set option. The existing `[Font]` character set options MUST keep working for other text (for example
  spell names from a game in another language).
- **FR-013** (amended 2026-12-19: looked up in the mod's fonts folder first, then the SKSE one, and merged into the HUD
  font so it only adds the glyphs the HUD font lacks): A language's font MUST be a file name looked up in the SKSE fonts folder (`SKSE/Plugins/Fonts/`, the
  folder the SKSE Menu Framework loads fonts from, so one file serves the page and the HUD), then in the mod's fonts
  folder (`SKSE/Plugins/IntegratedMagics/resources/fonts/`, HUD only). A missing font MUST fall back to `[Font] Path`,
  then to the bundled font, with the always-on warning of spec 022.
- **FR-014**: A font change caused by a language switch MUST follow the spec 011 rebuild rules (never between the start
  and end of a frame's drawing) and MUST keep the spec 011 size guard. The font file of a switch MUST be read off the
  frame path (in the background); until it is read, the previous font stays, so the font may follow the text a few
  frames later.
- **FR-015**: The font size MUST stay the `styles.ini` `[Font] Size` value; the language does not set a size.

**Shipped content and compatibility**

- **FR-016**: The mod MUST ship three language files: `en.json` (today's 378 English texts), `zh.json` (the Simplified
  Chinese translation of spec 022, 2,622 texts, 2,207 of them atlas icon names) and `pt.json` (a new Portuguese
  translation of the 378 `en.json` texts; atlas group and icon names are not part of it and show as in English).
- **FR-016a**: The Portuguese translation MUST keep every placeholder (`{}`), line break and `##` ID of the English text
  in the same order, and MUST NOT translate key names shown as key names (for example `Shift`, `LT`).
- **FR-017**: The old `IntegratedMagic_Strings.txt` MUST no longer be read; when it is found at start, one always-on log
  line MUST say it is ignored and name the conversion script. The mod MUST stop shipping it, and the optional
  `packaging/optional/chinese-simplified/` package and its README MUST be replaced by `zh.json`.
- **FR-017a**: A conversion script MUST ship with the mod's tools that turns a `key=value` strings file into a language
  file (asking for or taking the language's name and optional font), keeping every text and escape.
- **FR-018**: A player who never opens the language option MUST see the same English menu text as before the change.

**Diagnostics**

- **FR-019**: The log MUST show (debug build) the languages found at start (file, name, font, number of texts), the
  active language and each switch; and (always) every skipped file, a missing chosen language and a missing font.

### Key Entities

- **Language file**: one file per language in the languages folder. Attributes: file name (identifies the language in
  the saved choice), self-name (shown in the list), font name (optional), texts (key → value).
- **Language list**: the languages found at game start, in a stable order (English first, then by file name).
- **Active language**: the language whose texts the mod shows; saved in the mod's settings by file name.

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: A player changes the mod's language from the General tab in under 10 seconds, with no file copied and no
  restart.
- **SC-002**: After a switch to Simplified Chinese with its font present, 0 characters of the mod's translated text are
  drawn as missing-character marks in the HUD and popup.
- **SC-003**: A new language added by dropping one file appears in the list on the next launch in 100% of cases where
  the file is valid; an invalid file never prevents the other languages from loading.
- **SC-004**: With 10 language files of today's size, the game start takes no more than 100 ms longer than with the
  single strings file, and frame time while playing is unchanged.
- **SC-005**: With English active, every text of the menu is identical to the text before the change (no missing or
  changed label).
- **SC-006**: `pt.json` covers 100% of the 378 keys of `en.json`, and every one of its values keeps the placeholders of
  its English text.
- **SC-007**: With Chinese active, its font present and the framework's Chinese glyph language on, the mod's settings
  page shows its Chinese text with 0 missing-character marks; with that option off, the FR-011a notice is shown and
  the HUD still shows 0 missing-character marks.

## Assumptions

- The keys stay the same as in today's strings file; only the container changes. A translation tool or script to
  convert a `key=value` file to the new format is part of the feature, so the two shipped files are produced from the
  existing ones.
- "ch.json" in the request means Simplified Chinese; the shipped file uses the code `zh` (`zh.json`), and any file
  name works since the list shows each language's own name.
- The folder is read at game start only; a file added while the game runs shows up at the next launch.
- The language choice is a global setting (all saves), stored with the mod's other settings, and is not part of
  presets.
- Spell, shout and power names come from the game and are not translated by this feature.
- Translations other than English, Simplified Chinese and Portuguese are written by players or translators, not by this
  feature.
- The shipped `zh.json` uses a font the mod can ship or that the player installs; the README says which font it names
  and where to put it if the mod does not ship one (font licensing is checked in the plan).
