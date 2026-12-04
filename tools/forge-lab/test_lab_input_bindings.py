import unittest
from lab_input_bindings import keyboard_mouse_alternatives


class InputFixtureTests(unittest.TestCase):
    def test_appends_only_actions_and_preserves_original(self):
        original = 'settings = { mouse_acceleration = 0 }\nStratagem = { Up = [] }\n'
        result = keyboard_mouse_alternatives(original)
        self.assertTrue(result.startswith(original))
        self.assertEqual(result.count('input = "j"'), 3)
        self.assertEqual(result.count('input = "k"'), 2)
        self.assertIn('FireDualWieldLeft', result)
        self.assertEqual(result.count('device_type = "Mouse"'), 5)
        self.assertEqual(result.count('device_type = "PadDS"'), 5)

    def test_refuses_existing_action_groups(self):
        for name in ('Avatar', 'Vehicle', 'Menu'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                keyboard_mouse_alternatives(name+' = { Fire = [] }')


if __name__ == '__main__':
    unittest.main()
