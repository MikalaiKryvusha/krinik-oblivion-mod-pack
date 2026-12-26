"""Exercise the delivery gate on disposable eight-variant exports."""
from contextlib import redirect_stdout
from copy import deepcopy
from hashlib import sha256
from io import StringIO
import json
from pathlib import Path
import runpy
from tempfile import TemporaryDirectory
import unittest

api = runpy.run_path(str(Path(__file__).with_name("cumulative.py")))
check = api["check_release_content"]
NOTES = ("<!-- krinik-game: 1.512.105.0 sha256:" + "a"*64 + " -->\n"
         "<!-- krinik-voice: independent -->\n## Русский\nВыпуск готов.\n## English\nRelease notes.\n")


def fixture(version):
    def profiles(primary):
        return [dict(id=edition, language=lang, voice="original" if (lang == "en") == primary else "SynthVoiceRu",
                     artifacts=["guide"]) for edition in ("fixed", "full") for lang in ("ru", "en")]
    data = b"%PDF-1.4\nfixture\n%%EOF"
    digest = sha256(data).hexdigest()
    guide = dict(path=f"KrinikOblivionModPack/Krinik_Oblivion_Mod_Pack_{version}_guide.pdf",
                 source="payload/" + digest, size=len(data), sha256=digest)
    return dict(release=version, gameVersion="1.512.105.0", executableSha256="a"*64,
                profiles=profiles(True), voiceVariants=profiles(False), artifacts={"guide":guide}), data


def export(folder, catalog, pdf):
    files = []
    for path, name, data in [("catalog.json", "catalog.bin", json.dumps(catalog).encode()),
                             (catalog["artifacts"]["guide"]["source"], "guide.bin", pdf)]:
        (folder/name).write_bytes(data)
        files.append(dict(path=path, asset=name, size=len(data), sha256=sha256(data).hexdigest()))
    version = catalog["release"]
    manifest = dict(format=1, tag="v"+version, version=version, files=files, groups=[],
                    root="Krinik_Oblivion_Mod_Pack_"+version.replace(".", "_"))
    (folder/"manifest.json").write_text(json.dumps(manifest), "utf8")
    return manifest


class ReleaseContent(unittest.TestCase):
    def test_one_wrong_variant_missing_or_both_guides(self):
        for i in range(8):
            for keys in (["old"], [], ["guide","old"]):
                cat, _ = fixture("0.5.0")
                cat["artifacts"]["old"] = fixture("0.4.4")[0]["artifacts"]["guide"]
                profile = (cat["profiles"]+cat["voiceVariants"])[i]
                profile["artifacts"] = keys
                with self.subTest(i=i, keys=keys), self.assertRaisesRegex(ValueError, profile["id"]+"/"+profile["language"]+"/"+profile["voice"]):
                    check(cat, NOTES)

    def test_notes(self):
        cat, _ = fixture("0.5.0")
        for marker in ("**Тестовая сборка 0.5.0.**", "ПРОБНАЯ&nbsp;СБОРКА", "тестовая\n**сборка**",
                       "Сборка пока не вышла.", "**Test build 0.5.0.**", "TEST-BUILD", "Trial build", "Test<br>build",
                       "This build has not been released.", "<!-- draft: replace before release -->"):
            with self.subTest(marker=marker), self.assertRaisesRegex(ValueError, "marker|draft"):
                check(cat, NOTES+marker)
        check(cat, NOTES+"Тестировали обновление. We tested the update.")

    def test_stage_refuses_before_output_then_retries(self):
        with TemporaryDirectory() as tmp, redirect_stdout(StringIO()):
            root = Path(tmp)
            source, out, notes = root/"export", root/"delivery", root/"notes.md"
            source.mkdir()
            cat, pdf = fixture("0.5.0")
            broken = deepcopy(cat)
            broken["artifacts"]["guide"]["path"] = fixture("0.4.4")[0]["artifacts"]["guide"]["path"]
            for trial, marker in ((broken, ""), (cat, "Тестовая сборка"), (cat, "Test build")):
                export(source, trial, pdf)
                notes.write_text(NOTES+marker, "utf8")
                with self.assertRaisesRegex(ValueError, "Release content"):
                    api["stage"](source, None, out, notes)
                self.assertFalse(out.exists())
                self.assertFalse((root/"delivery.notes.md").exists())
            notes.write_text(NOTES, "utf8")
            result = api["stage"](source, None, out, notes)
            self.assertEqual(result["format"], 1)
            self.assertNotIn("base", result)
            patch = root/"patch"
            export(source, *fixture("0.5.1"))
            self.assertEqual(api["stage"](source, out, patch, notes)["format"], 2)


if __name__ == "__main__":
    unittest.main()
