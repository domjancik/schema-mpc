import unittest
from unittest.mock import Mock

from mpc_project import ProjectFlow, ProjectName


class FlowTests(unittest.TestCase):
    def test_names_are_safe_filenames_and_exact_search_tokens(self):
        self.assertEqual(ProjectName("schema-run_01").filename, "schema-run_01.xpj")
        for name in ("../original", "foo.xpj", "", "foo bar", "-wrong", "a" * 33):
            with self.subTest(name=name), self.assertRaises(ValueError):
                ProjectName(name)

    def test_existing_save_destination_is_rejected_before_ui_input(self):
        flow = ProjectFlow(None, lambda _: True)
        with self.assertRaises(FileExistsError):
            flow.save_copy(ProjectName("existing"))

    def test_missing_load_destination_is_rejected_before_ui_input(self):
        flow = ProjectFlow(None, lambda _: False)
        with self.assertRaises(FileNotFoundError):
            flow.load(ProjectName("missing"))

    def test_unexpected_search_result_is_never_loaded(self):
        ui = Mock()
        ui.verify_text.side_effect = RuntimeError("Wrong project")
        flow = ProjectFlow(ui, lambda _: True)
        with self.assertRaisesRegex(RuntimeError, "Wrong project"):
            flow.load(ProjectName("target"))
        ui.verify_text.assert_called_once_with((483, 310, 700, 45), "target.xpj")
        self.assertNotIn((("single_project", 1171, 769), {}), ui.click_on.call_args_list)


if __name__ == "__main__":
    unittest.main()
