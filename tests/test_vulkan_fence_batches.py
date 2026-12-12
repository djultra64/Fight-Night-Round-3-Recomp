"""Native contract for the SDK wait, using a fake driver. Work by djultra64."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


def helper(sdk):
    file = sdk / 'src/graphics/vulkan/command_processor.cpp'
    source = file.read_text(encoding='utf-8')
    start = source.index('static VkResult WaitForSubmissionFences(')
    end = source.index('\n}', start) + 2
    if source.count('WaitForSubmissionFences(') != 2:
        raise ValueError('expected one helper and one blocking call')
    return source[start:end]


@unittest.skipUnless(os.name == 'nt', 'Windows Vulkan wait contract')
class FenceBatches(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        sdk = os.environ.get('FNR3_TEST_SDK')
        compiler = shutil.which('clang-cl') or shutil.which('cl.exe')
        if not sdk or not compiler:
            raise unittest.SkipTest('set FNR3_TEST_SDK and supply clang-cl or MSVC')
        cls.folder = tempfile.TemporaryDirectory(prefix='fnr3-fences-')
        cls.addClassCleanup(cls.folder.cleanup)
        home = Path(cls.folder.name)
        cls.exe = home / 'contract.exe'
        unit = home / 'contract.cpp'
        unit.write_text('#include <vulkan/vulkan.h>\n#include <cstdlib>\n' +
                        helper(Path(sdk)) + HARNESS, encoding='utf-8')
        subprocess.run([compiler, '/std:c++17', '/O2', '/EHsc', '/MD',
                        '/I' + str(Path(sdk) / 'thirdparty/vulkan-headers/include'),
                        str(unit), '/Fe:' + str(cls.exe)], cwd=home, check=True, timeout=120)

    def test_exact_coverage(self):
        for count in (0, 1, 63, 64, 65, 70, 75, 76, 80, 112, 128, 129, 160, 257):
            with self.subTest(count=count):
                subprocess.run([self.exe, str(count), '0', '0'], check=True, timeout=5)

    def test_no_progress_past_failed_batch(self):
        for failure in (1, 2, 3):
            for status in (-4, -1, 2):
                with self.subTest(batch=failure, status=status):
                    subprocess.run([self.exe, '160', str(failure), str(status)],
                                   check=True, timeout=5)


HARNESS = r"""
static VkFence items[257]{};
static unsigned total, seen, calls, fail;
static VkResult status;

static VKAPI_ATTR VkResult VKAPI_CALL MockWait(VkDevice, uint32_t count,
    const VkFence* fences, VkBool32 all, uint64_t timeout) {
  if (!count || count > 64 || fences != items + seen || seen + count > total ||
      all != VK_TRUE || timeout != UINT64_MAX) std::abort();
  if (++calls == fail) return status;
  seen += count;
  return VK_SUCCESS;
}

int main(int argc, char** argv) {
  if (argc != 4) return 1;
  total = std::atoi(argv[1]);
  fail = std::atoi(argv[2]);
  status = VkResult(std::atoi(argv[3]));
  auto result = WaitForSubmissionFences(MockWait, VK_NULL_HANDLE, items, total);
  if (fail) return result != status || calls != fail || seen != 64 * (fail - 1);
  return result != VK_SUCCESS || seen != total || calls != (total + 63) / 64;
}
"""
