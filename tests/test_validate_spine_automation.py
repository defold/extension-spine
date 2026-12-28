"""Run with python3 -m unittest discover -s tests -p test_validate_spine_automation.py."""

from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

from scripts import validate_spine_automation as validator


class WrapperDiscoveryTest(unittest.TestCase):
    def setUp(self):
        project = tempfile.TemporaryDirectory()
        self.addCleanup(project.cleanup)
        self.project = Path(project.name).resolve()
        self.local = self.project / "automation-bridge-python"
        # Isolate tests from wrappers installed on the developer's machine.
        for context in (patch.object(sys, "path", []), patch.dict(sys.modules)):
            context.start()
            self.addCleanup(context.stop)
        for name in ("automation_bridge", "automation_bridge.editor"):
            sys.modules.pop(name, None)

    def wrapper(self, root):
        package = root / "automation_bridge"
        package.mkdir(parents=True)
        (package / "__init__.py").touch()
        (package / "editor.py").touch()
        return package / "editor.py"

    def test_installed_wrapper_without_project_copy(self):
        installed = self.project / "site-packages"
        expected = self.wrapper(installed)
        sys.path.append(str(installed))
        self.assertEqual(Path(validator.load_editor(self.project, None).__file__), expected)

    def test_project_copy_overrides_installed_wrapper(self):
        installed = self.project / "site-packages"
        self.wrapper(installed)
        sys.path.append(str(installed))
        expected = self.wrapper(self.local)
        self.assertEqual(Path(validator.load_editor(self.project, None).__file__), expected)

    def test_explicit_wrapper_overrides_project_copy(self):
        self.wrapper(self.local)
        root = self.project / "external"
        expected = self.wrapper(root)
        args = validator.parse_args(["--wrapper-root", str(root)])
        self.assertEqual(Path(validator.load_editor(self.project, args.wrapper_root).__file__), expected)

    def test_invalid_explicit_path_does_not_fall_back(self):
        self.wrapper(self.local)
        with self.assertRaisesRegex(FileNotFoundError, "--wrapper-root"):
            validator.load_editor(self.project, self.project / "missing")

    def test_missing_wrapper_explains_setup(self):
        with self.assertRaisesRegex(ModuleNotFoundError, "README.md"):
            validator.load_editor(self.project, None)


class SceneSummaryTest(unittest.TestCase):
    def test_element_api(self):
        required = set(validator.REQUIRED_CAPABILITIES)
        self.assertTrue({"elements", "element", "scene.pagination"} <= required)
        self.assertFalse({"nodes", "node"} & required)
        game = Mock(spec=["elements_page", "scene", "element_by_id"])
        game.elements_page.return_value = SimpleNamespace(
            elements=[SimpleNamespace(id="e:1")], matched=3, total=4,
            raw={"active_collections": ["main"]},
        )
        game.scene.return_value = {"root": {"type": "goc"}}
        game.element_by_id.return_value = SimpleNamespace(raw={"name": "player"})

        summary = validator.scene_summary(game)
        game.element_by_id.assert_called_once_with("e:1", include="basic")
        self.assertEqual((summary["matched"], summary["total"]), (3, 4))
        self.assertEqual(summary["active_collections"], ["main"])
        self.assertEqual(summary["representative_node"]["name"], "player")
