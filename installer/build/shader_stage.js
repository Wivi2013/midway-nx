// The worker's part of the shader stage: the translated GLSL through the repository's Python passes, and the package.
import { put, toolAt } from './tool.js';
import { describeShaders, shaderCache, toGlsl, toHlsl, toSpirv } from '../shaders.js';

let python;
function passes({ pyodide, scripts }) {
  python ??= (async () => {
    const { loadPyodide } = await import(new URL('pyodide.mjs', pyodide).href);
    const py = await loadPyodide({ indexURL: pyodide });
    for (const [name, bytes] of scripts) put(py.FS, `/tools/${name}`, bytes);
    py.runPython(`
import sys
sys.path.insert(0, '/tools')
import os
import deko3d_glsl, deko3d_glsl_opt, shader_package
import renut_early_alpha, midway_shadow_far, midway_nan_position, midway_water_gather

# tools/switch_shaders.ps1's changes to the translator's HLSL, one shader's text at a time.
def changed(name, text):
    if not name.startswith('ps_'):
        return text
    path = '/tmp/' + name + '.hlsl'
    with open(path, 'w', encoding='utf-8', newline='\\n') as f:
        f.write(text)
    renut_early_alpha.one((path, 24))
    with open(path, 'rb') as f:
        text = f.read().decode('utf-8')
    os.remove(path)
    return midway_shadow_far.fix(text)[0]

def finished(name, text):
    stage = 'frag' if name.startswith('ps_') else 'vert'
    text, _ = deko3d_glsl.convert(text, stage, deko3d_glsl.DEFAULT_UBO_MAP, 'handle')
    text = deko3d_glsl_opt.optimise(text, stage=stage, name=name[3:])
    if stage == 'frag':
        text = midway_nan_position.pixel(text)[0]
    elif name[3:] in midway_nan_position.CASTERS:
        text = midway_nan_position.vertex(text)[0]
    return midway_water_gather.fix(text) if name[3:] == midway_water_gather.NAME else text

def package(shaders, table):
    version1 = shader_package.version1_package({name: bytes(text) for name, text in shaders.to_py().items()})
    return shader_package.installed_package(version1, table)`);
    return py;
  })();
  return python;
}

export const shaderTasks = {
  async describe({ shaders, header }, { toolchain }) {
    return describeShaders(await toolAt(toolchain, 'xenos-recomp'), shaders, header);
  },

  // Some containers -> Map of name -> the finished GLSL.
  async translate({ shaders, header }, setup) {
    const recomp = await toolAt(setup.toolchain, 'xenos-recomp'), python = (await passes(setup)).globals, containers = new Map(shaders.entries());
    const changed = python.get('changed'), hlsl = new Map();
    for (const [file, text] of await toHlsl(recomp, containers, header)) {
      const [, kind, hash] = /^\/\/ (pixel|vertex) shader {2}hash=0x([0-9A-F]{16}) /.exec(text);
      hlsl.set(file, changed(`${kind[0]}s_${hash}`, text));
    }
    const spirv = await toSpirv(recomp, containers, header, hlsl);
    const glsl = await toGlsl(await toolAt(setup.toolchain, 'spirv-cross'), spirv);
    const finished = python.get('finished'), encoder = new TextEncoder();
    return new Map([...glsl].map(([name, text]) => [name, encoder.encode(finished(name, text))]));
  },

  async cache({ glsl, lines }, { toolchain }) {
    return shaderCache(await toolAt(toolchain, 'shader-cache'), glsl, lines);
  },

  async package({ glsl, table }, setup) {
    const result = (await passes(setup)).globals.get('package')(glsl, table);
    const bytes = result.toJs();
    result.destroy();
    return bytes;
  },
};
