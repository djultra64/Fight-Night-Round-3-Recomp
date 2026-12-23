"""Link a contract with the real objects of a finished Linux SDK build.

Work: djultra64. Run inside the build's own toolchain environment. The build
tree is only read. Replacement sources are compiled with the production flags.
"""
import json
from pathlib import Path
import shlex
import subprocess

GRAPHICS = 'rexglue-sdk/src/graphics/CMakeFiles/rexgpu-xenos.dir/'


class XenosObjects:
    def __init__(self, sdk, build, output):
        self.sdk, self.build, self.output = Path(sdk), Path(build), Path(output)
        # Ninja's read-only query. The SDK does not export its own commands.
        listing = subprocess.run(['ninja', '-C', str(self.build), '-t', 'compdb'], check=True,
                                 capture_output=True, text=True).stdout
        self.commands = {}
        for entry in json.loads(listing[listing.index('[\n'):]):
            source = Path(entry['file'])
            if entry['output'].startswith(GRAPHICS) and source.is_relative_to(self.sdk) and source.suffix == '.cpp':
                self.commands[source.relative_to(self.sdk).as_posix()] = shlex.split(entry['command'])
        ninja = (self.build / 'build.ninja').read_text()
        rule = ninja[ninja.index('out/linux-amd64/librexgpu-xenos.so: CXX_SHARED_LIBRARY_LINKER'):]
        rule = rule[:rule.index('\n\n')]
        self.objects = [name for name in rule.split(' | ')[0].split() if name.endswith('.o')]
        libraries = next(line for line in rule.splitlines() if ' LINK_LIBRARIES = ' in line)
        self.libraries = [word for word in shlex.split(libraries.split(' = ', 1)[1]) if not word.startswith('-Wl,-rpath')]

    def compile(self, source, name, like='src/graphics/vulkan/command_processor.cpp', flags=()):
        """Compile with the production command of another SDK source."""
        command = list(self.commands[like])
        output = self.output / name
        command[command.index('-o') + 1] = str(output)
        command[command.index('-c') + 1] = str(source)
        # A precompiled header cannot be shared with a different access rule.
        while '-include-pch' in command:
            at = command.index('-include-pch') - 1
            del command[at:at + 4]
        directory = (self.sdk / like).parent
        command += ['-iquote', str(directory), '-iquote', str(self.sdk / 'src/graphics'), *flags]
        subprocess.run(command, cwd=self.build, check=True)
        return output

    def link(self, name, main, replacements=(), flags=()):
        """Link main with every production object, except the replaced sources."""
        replaced = dict(replacements)
        objects = []
        for item in self.objects:
            source = item.removeprefix(GRAPHICS).removesuffix('.o')
            objects.append(str(replaced.pop('src/graphics/' + source, self.build / item)))
        if replaced:
            raise ValueError('Unknown production objects: ' + ', '.join(replaced))
        output = self.output / name
        subprocess.run([self.commands['src/graphics/command_processor.cpp'][0], '-pthread', str(main), *objects,
                        *self.libraries, '-Wl,-rpath,' + str(self.sdk / 'out/linux-amd64'), *flags,
                        '-o', str(output)], cwd=self.build, check=True)
        return output

    def without_patch(self, patch, source):
        """Return the source as it was before one of the accepted patches."""
        home = self.output / ('without-' + Path(patch).stem)
        copy = home / source
        copy.parent.mkdir(parents=True, exist_ok=True)
        copy.write_bytes((self.sdk / source).read_bytes())
        subprocess.run(['git', 'apply', '--no-index', '--reverse', '--include=' + source, str(patch)], cwd=home, check=True,
                       env={'PATH': '/usr/bin:/bin', 'GIT_CEILING_DIRECTORIES': str(home.parent)})
        if copy.read_bytes() == (self.sdk / source).read_bytes():
            raise ValueError('Patch was not reversed: ' + str(patch))
        return copy
