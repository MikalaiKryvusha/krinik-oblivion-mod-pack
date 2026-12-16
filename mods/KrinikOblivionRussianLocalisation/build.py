"""Compile only approved keys for active plugins. MagicLoader repeats the check at cook time."""
from pathlib import PurePath


def select(language, plugins, sources, approved):
    if language != "ru":
        return {}
    active = {name.casefold() for name in plugins}
    result = {}
    for plugin, translations in approved.items():
        if not translations or plugin.casefold() not in active:
            continue
        if PurePath(plugin).name != plugin or not plugin.lower().endswith(".esp"):
            raise ValueError(plugin)
        stem = plugin[:-4]
        source = stem + ".json"
        if source not in sources:
            continue
        original = sources[source]["NewStrings"]
        strings = {}
        for key, row in translations.items():
            # A renamed or rewritten English string goes back for review.
            if original.get(key) != row["en"] or not row["ru"].strip():
                raise ValueError(f"{plugin} needs review: {key}")
            strings[key] = row["ru"]
        if strings:
            result["KrinikOblivionRussianLocalisation_" + source] = {
                "RequiresActivePlugin": [plugin], "RequiresJson": [source],
                "LoadAfter": [source], "NewStrings": strings}
    return result


def compose(language, plugins, sources, files, modules):
    """Return only overrides backed by an enabled ESP, supplied by the active edition."""
    if language != "ru":
        return {}, {}
    from pathlib import Path
    import runpy
    helpers = runpy.run_path(str(Path(__file__).with_name("fields.py")))
    patch_fields = helpers["localise"]
    translated, overrides = {}, {}
    active = {p.casefold() for p in plugins}
    for module in modules:
        plugin = module["plugin"]
        if plugin.casefold() not in active or plugin not in files:
            continue
        strings = module["strings"]
        stem = plugin[:-4]
        name = "KrinikOblivionRussianLocalisation_" + stem + ".json"
        if strings:
            if stem + ".json" not in sources:
                continue
            translated.update(select(language, plugins, sources, {plugin: strings}))
        if module["fields"] or module.get("messages"):
            changed, additions = patch_fields(plugin, files[plugin](), module["fields"])
            if module.get("messages"):
                changed, messages = helpers["localise_messages"](plugin, changed, module["messages"])
                if messages.keys() & additions.keys():
                    raise ValueError(f"Duplicate script key in {plugin}")
                additions.update(messages)
            overrides[plugin] = changed
            recipe = translated.setdefault(name, {"RequiresActivePlugin": [plugin], "NewStrings": {}})
            if recipe["NewStrings"].keys() & additions.keys():
                raise ValueError(f"Duplicate translation in {plugin}")
            recipe["NewStrings"].update(additions)
    return translated, overrides
