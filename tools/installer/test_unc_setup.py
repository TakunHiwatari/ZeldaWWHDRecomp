"""Shader generation folders and a synthetic shader build."""
import os
from pathlib import Path
import shutil
import sys
import tempfile
import unittest
from unittest.mock import patch

import shader_prebuild as prebuild

PACKAGE = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PACKAGE / 'tools'))
import shaderprep


class GenerationFolders(unittest.TestCase):
    def test_inherits_permissions_and_retries_collision(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            collision = root / 'generation-aaaaaaaa'
            collision.mkdir()
            with patch.object(prebuild.secrets, 'token_hex', side_effect=['aaaaaaaa', 'bbbbbbbb']), \
                 patch.object(prebuild.os, 'mkdir', wraps=os.mkdir) as mkdir:
                result = prebuild.create_generation(root)
            self.assertEqual(result, root / 'generation-bbbbbbbb')
            self.assertEqual(mkdir.call_count, 2)
            for call in mkdir.call_args_list:
                self.assertEqual(len(call.args), 1)  # no mode=0o700
                self.assertEqual(call.kwargs, {})
            (result / 'headstart.bin').write_bytes(b'synthetic')
            self.assertEqual(list(collision.iterdir()), [])

    def test_permission_error_is_not_retried(self):
        with patch.object(prebuild.os, 'mkdir', side_effect=PermissionError('denied')) as mkdir:
            with self.assertRaises(PermissionError):
                prebuild.create_generation('unused')
            mkdir.assert_called_once()

    def test_collision_retries_are_bounded(self):
        with patch.object(prebuild.os, 'mkdir', side_effect=FileExistsError()) as mkdir:
            with self.assertRaises(FileExistsError):
                prebuild.create_generation('unused')
            self.assertEqual(mkdir.call_count, 100)

    def build_headstart(self, root):
        game = root / 'synthetic game'
        game.mkdir()
        (game / 'synthetic.sharcfb').write_bytes(b'synthetic archive identity, no shaders')
        template = root / 'template.bin'
        shaderprep.write_template(shaderprep.TemplateBuilder().document(), template)
        cache = root / 'shader-prebuild'
        result = prebuild.prepare(game, template, None, cache, PACKAGE, python=sys.executable)
        self.assertEqual(result['status'], 'warm_pending', result)
        generation = Path(result['generation'])
        self.assertTrue((generation / 'headstart.bin').is_file())
        self.assertTrue((cache / 'active.json').is_file())
        self.assertTrue(generation.is_dir())
        shutil.rmtree(generation)

    def test_real_shader_builder_local(self):
        with tempfile.TemporaryDirectory() as temporary:
            self.build_headstart(Path(temporary))


if __name__ == '__main__':
    unittest.main(verbosity=2)
