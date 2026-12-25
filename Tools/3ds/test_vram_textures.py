#!/usr/bin/env python3
"""Static check of the 3dbrew pitfall rule I-MEM-13: no
4-bit texture (GPU_L4, GPU_A4, GPU_ETC1) sampled by unit 1 lives in VRAM.
And (rule 6) that no draw follows a GPU copy with its images bound as before.

Only the native renderer's copies of images (renderer.hpp VideoImages) may put
a 4-bit texture there, and its unit 1 keeps to the linear bytes. Over every
C/C++ file under Source/ except tests (comments and string literals removed):
  1. no VRAM allocator is named (vramAlloc, vramMemAlign, vramRealloc,
     C3D_TexInitVRAM, C3D_TexInitShadow*) but, in native/renderer.cpp, the one
     of Renderer::placeCopy and the one of Renderer::shareMeshes (the place of
     the meshes' copies, `meshPlace`, which no function that knows a texture
     names), and C3D_TexInitVRAM with a literal format of 8 bits or more: any
     other texture reaches VRAM only through C3D_TexInitWithParams with onVram
     true;
  2. every C3D_TexInitWithParams call with onVram not literally false has a
     format that is a literal of 8 bits or more, or `entry->texture.fmt` in a
     function that refuses every extent but rgba8, or `texture.fmt` in
     placeWorldTexture when every call passes the cache's `gpu`
     (`auto& gpu = entry->texture`) and every allocation of the cache's
     texture takes its format from gpuFormat (rule 4);
  3. a cache entry's borrowed VRAM pixels (gpuCaptureCommit with an
     attachment) only follow gpuCaptureTexture, which takes rgba8 only;
  4. gpuFormat (the texture cache) maps rgba8 to GPU_RGBA8 and names no 4-bit
     format;
  5. unitReadsVideo (native/renderer.hpp) refuses GPU_ETC1, GPU_L4 and GPU_A4 on
     unit 1, Renderer::emit takes the linear bytes for unit 1 where it does, and
     binds them. That every draw follows it is the host engine test's to show
     (tests/native_engine_stubs/citro3d.h recordDraw, control "video-unit-1");
  6. the PICA's texture cache is emptied after every GPU copy: a draw empties
     it when it binds an image (pica_direct.hpp status), so in
     native/renderer.cpp the first thing after a copy is forgetApplied() or a
     new target, never a draw, and forgetApplied forgets the images bound. The
     engine test cannot show the copies in the middle of a picture (heat haze,
     refraction): they are the console's alone.
Negative controls: each planted violation must be caught, and the same text
in a comment must not be. Needs no devkitARM.

    python3 -I Tools/3ds/test_vram_textures.py
"""
import importlib.util
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'Source'
_spec = importlib.util.spec_from_file_location('gpu_canary_runner', Path(__file__).resolve().parent / 'test_gpu_canary.py')
_runner = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_runner)
code_only, matching, function_bodies = _runner.code_only, _runner.matching, _runner.function_bodies

VRAM_ALLOCATOR = re.compile(r'\b(?:vramAlloc|vramMemAlign|vramRealloc|C3D_TexInitVRAM|C3D_TexInitShadow\w*)\s*\(')
WIDE_FORMATS = {'GPU_RGBA8', 'GPU_RGB8', 'GPU_RGBA5551', 'GPU_RGB565', 'GPU_RGBA4', 'GPU_LA8', 'GPU_HILO8',
                'GPU_L8', 'GPU_A8', 'GPU_LA4', 'GPU_ETC1A4'}
NARROW = re.compile(r'\bGPU_(?:L4|A4|ETC1)\b')
RGBA8_ONLY = 'extent.format!=NativeTextureFormat::rgba8'
RENDERER = 'Source/platforms/3ds/native/renderer.cpp'
RENDERER_RULE = 'Source/platforms/3ds/native/renderer.hpp'
# Whitespace removed: the rule, where emit() applies it, and the bind that follows.
UNIT_RULE = 'constexprboolunitReadsVideo(unsignedunit,GPU_TEXCOLORformat){returnunit!=1||(format!=GPU_ETC1&&format!=GPU_L4&&format!=GPU_A4);}'
UNIT_USE = ('if(n==1&&t->payload.other&&!unitReadsVideo(n,t->payload.value.fmt))linearOnly=linearBytes(t->payload);',
            '||(n==1&&linearOnly)){C3D_Texview=*sampler;if(n==1&&linearOnly)view.data=linearOnly;')
# The renderer's two ways into VRAM, and what each holds.
COPIES = {'placeCopy': 'copies of native images', 'shareMeshes': "the place of the meshes' copies"}
COPY = re.compile(r'\b(?:C3D_SyncTextureCopy|GX_TextureCopy)\s*\(')
AFTER_COPY = re.compile(r'\b(forgetApplied\s*\(\s*\)|(?:re)?target\s*\(|drawIndexed\s*\(|directDraw\s*\(|C3D_DrawElements\s*\()')


def split_arguments(text):
    """Top-level comma split of an argument list (without the outer brackets)."""
    parts, depth, start = [], 0, 0
    for i, c in enumerate(text):
        if c in '({[':
            depth += 1
        elif c in ')}]':
            depth -= 1
        elif c == ',' and depth == 0:
            parts.append(text[start:i].strip())
            start = i + 1
    parts.append(text[start:].strip())
    return parts


def enclosing_body(code, at):
    """The innermost function body of `code` containing position `at` (the
    definitions function_bodies finds, by position)."""
    best = None
    for match in re.finditer(r'\b([A-Za-z_]\w*)\s*\(', code):
        if match.start() > at:
            break
        if match.group(1) in _runner.KEYWORDS:
            continue
        close = matching(code, match.end() - 1, '(', ')')
        rest = re.match(r'\s*(?:const\s*)?(?:noexcept\s*)?\{', code[close + 1:]) if close > 0 else None
        before = code[:match.start()].rstrip()
        if not rest or not before or before[-1] in '=,(!&|?+-]' or before.endswith('return') or (before[-1] == ':' and not before.endswith('::')):
            continue
        brace = close + 1 + rest.end() - 1
        end = matching(code, brace, '{', '}')
        if brace <= at <= end and (best is None or end - brace < best[1] - best[0]):
            best = (brace, end)
    return code[best[0]:best[1] + 1] if best else ''


def params_of(code, name, before):
    """The brace list a C3D_TexInitParams variable is made from, and any later
    member writes (nearest definition before the call)."""
    definitions = [m for m in re.finditer(r'\bC3D_TexInitParams\s+' + re.escape(name) + r'\s*(?:=\s*)?\{', code) if m.start() < before]
    if not definitions:
        return None, ['no definition']
    brace = definitions[-1].end() - 1
    writes = [m.group(0) for m in re.finditer(r'\b' + re.escape(name) + r'\s*\.\s*(?:onVram|format)\s*=', code)]
    return code[brace + 1:matching(code, brace, '{', '}')], writes


def cache_formats_only(code):
    """placeWorldTexture moves only cache textures: each call passes `gpu`, bound to
    entry->texture in the calling function, and each allocation of entry->texture or
    gpu names gpuFormat(...) as its format (literal list or a parameter variable)."""
    calls = [m for m in re.finditer(r'\bplaceWorldTexture\s*\(', code) if not code[:m.start()].rstrip().endswith('bool')]
    if not calls:
        return False
    for m in calls:
        close = matching(code, m.end() - 1, '(', ')')
        if split_arguments(code[m.end():close])[0] != 'gpu':
            return False
        if not re.search(r'auto\s*&\s*gpu\s*=\s*entry\s*->\s*texture\s*;', enclosing_body(code, m.start())):
            return False
    for m in re.finditer(r'\bC3D_TexInitWithParams\s*\(\s*&\s*(?:entry\s*->\s*texture|gpu)\s*,', code):
        open_ = code.index('(', m.start())
        params = split_arguments(code[open_ + 1:matching(code, open_, '(', ')')])[2]
        if not params.startswith('{'):
            listed, writes = params_of(code, params, m.start())
            if listed is None or writes:
                return False
            params = '{' + listed + '}'
        fields = split_arguments(params[1:-1])
        if len(fields) != 6 or not fields[3].startswith('gpuFormat('):
            return False
    return True


def findings_for(files, sites=None):
    """Findings; `sites` (a list) collects every VRAM allocation the rules accepted."""
    found = []
    for label, text in files.items():
        code = code_only(text)
        line = lambda at: code.count('\n', 0, at) + 1
        for m in VRAM_ALLOCATOR.finditer(code):
            if label == RENDERER and m.group(0) == 'vramMemAlign(':
                body, bodies = enclosing_body(code, m.start()), function_bodies(code)
                if holds := next((what for name, what in COPIES.items() if body == bodies.get(name)), None):
                    if sites is not None:
                        sites.append(f'{label}:{line(m.start())} {holds}')
                    continue
            if m.group(0) == 'C3D_TexInitVRAM(':
                arguments = split_arguments(code[m.end():matching(code, m.end() - 1, '(', ')')])
                if len(arguments) == 4 and arguments[3] in WIDE_FORMATS:
                    if sites is not None:
                        sites.append(f'{label}:{line(m.start())} {arguments[3]}')
                    continue
            found.append(f'{label}:{line(m.start())}: VRAM allocator {m.group(0)}')
        packed = re.sub(r'\s', '', code) if label in (RENDERER, RENDERER_RULE) else ''
        if label == RENDERER_RULE and UNIT_RULE not in packed:
            found.append(f'{label}: unitReadsVideo is not the rule of I-MEM-13')
        if label == RENDERER_RULE and 'applied.textureValid=applied.environmentValid=0;' not in function_bodies(code).get('forgetApplied', ''):
            found.append(f'{label}: forgetApplied keeps the images bound')
        if label == RENDERER:
            found += [f'{label}: emit() lost {use[:60]}...' for use in UNIT_USE if use not in packed]
            # emit() and the kept draw each bind the images by themselves: both need the rule.
            if packed.count(UNIT_USE[0]) not in (0, 2):
                found.append(f'{label}: {packed.count(UNIT_USE[0])} of the 2 places that bind the images apply the rule of unit 1')
            found += [f"{label}: {name}() names the meshes' place beside an image" for name, body in function_bodies(code).items()
                      if name != 'releaseAfterContextDestroyed' and 'meshPlace' in body and re.search(r'\btextures\b|\bcopyQueue\b|\bt\.bytes\b', body)]
            for m in COPY.finditer(code):
                after = AFTER_COPY.search(code, m.end())
                if not after or 'raw' in after.group(1).lower():
                    found.append(f'{label}:{line(m.start())}: a draw may follow this copy with the old texels in the cache')
        for m in re.finditer(r'\bC3D_TexInitWithParams\s*\(', code):
            close = matching(code, m.end() - 1, '(', ')')
            arguments = split_arguments(code[m.end():close])
            if len(arguments) != 3:
                found.append(f'{label}:{line(m.start())}: C3D_TexInitWithParams with {len(arguments)} arguments')
                continue
            params = arguments[2]
            if params.startswith('{'):
                fields, writes = split_arguments(params[1:-1]), []
            else:
                listed, writes = params_of(code, params, m.start())
                fields = split_arguments(listed) if listed is not None else []
            if writes or len(fields) != 6:
                found.append(f'{label}:{line(m.start())}: texture parameters not readable ({params}; {writes or len(fields)})')
                continue
            fmt, on_vram = fields[3], fields[5]
            if on_vram == 'false':
                continue
            body = enclosing_body(code, m.start())
            world = fmt == 'texture.fmt' and re.match(r'\{\s*constexpr', body) is not None and 'placeWorldTexture' in function_bodies(code) \
                and function_bodies(code)['placeWorldTexture'] == body and cache_formats_only(code)
            if fmt in WIDE_FORMATS or world or (fmt == 'entry->texture.fmt' and RGBA8_ONLY in body.replace(' ', '')):
                if sites is not None:
                    sites.append(f'{label}:{line(m.start())} {fmt}')
                continue
            found.append(f'{label}:{line(m.start())}: texture in VRAM (onVram={on_vram}) with format {fmt}')
        bodies = function_bodies(code)
        for m in re.finditer(r'\bgpuCaptureCommit\s*\(', code):
            close = matching(code, m.end() - 1, '(', ')')
            arguments = split_arguments(code[m.end():close])
            if len(arguments) == 2 and not code[m.start() - 5:m.start()].rstrip().endswith('void'):
                body = enclosing_body(code, m.start())
                if not re.search(r'\bgpuCaptureTexture\s*\(\s*' + re.escape(arguments[0]) + r'\s*,', body):
                    found.append(f'{label}:{line(m.start())}: VRAM attachment for {arguments[0]} without gpuCaptureTexture first')
        if 'gpuCaptureTexture' in bodies and RGBA8_ONLY not in bodies['gpuCaptureTexture'].replace(' ', ''):
            found.append(f'{label}: gpuCaptureTexture takes more than rgba8')
        if 'gpuFormat' in bodies:
            body = bodies['gpuFormat']
            if not re.search(r'case\s+NativeTextureFormat::rgba8\s*:\s*return\s+GPU_RGBA8\s*;', body):
                found.append(f'{label}: gpuFormat does not map rgba8 to GPU_RGBA8')
            found += [f'{label}: gpuFormat names {m.group(0)}' for m in NARROW.finditer(body)]
    return found


def sources():
    files = {}
    for path in sorted(SOURCE.rglob('*')):
        if path.suffix in ('.c', '.cc', '.cpp', '.h', '.hpp', '.inc') and 'tests' not in path.relative_to(SOURCE).parts and path.is_file():
            text = path.read_text(errors='replace')
            if 'C3D_' in text or 'vram' in text.lower() or 'gpuCapture' in text:
                files[str(path.relative_to(ROOT))] = text
    return files


def main():
    files = sources()
    output, failed = [], False
    sites = []
    found = findings_for(files, sites)
    failed |= bool(found)
    output += [f'COUNTEREXAMPLE {f}' for f in found]
    texture = 'Source/platforms/3ds/gx_texture_pica.cpp'
    gx = 'Source/platforms/3ds/gx_pica.cpp'
    calls = sum(len(re.findall(r'\bC3D_TexInitWithParams\s*\(', code_only(t))) for t in files.values())
    planted = '\nvoid planted(){C3D_Tex t;%s}\n'
    refraction = files[RENDERER].index('GX_BUFFER_DIM(block/16,0),count*block,8);')
    controls = (
        ('a 4-bit VRAM texture', {gx: files[gx] + planted % 'C3D_TexInitWithParams(&t,nullptr,{8,8,0,GPU_L4,GPU_TEX_2D,true});'}, True),
        ('a 4-bit VRAM texture through a parameter variable',
         {gx: files[gx] + planted % 'const C3D_TexInitParams p{8,8,0,GPU_A4,GPU_TEX_2D,true};C3D_TexInitWithParams(&t,nullptr,p);'}, True),
        ('a format the check cannot read', {gx: files[gx] + planted % 'C3D_TexInitWithParams(&t,nullptr,{8,8,0,someFormat(),GPU_TEX_2D,true});'}, True),
        ('a VRAM allocator', {gx: files[gx] + planted % 'void* p=vramAlloc(64);(void)p;'}, True),
        ('gpuFormat giving ETC1', {texture: files[texture].replace('case NativeTextureFormat::la4: return GPU_LA4;',
                                                                     'case NativeTextureFormat::la4: return GPU_ETC1;', 1)}, True),
        ('the rgba8 guard removed from gpuCaptureTexture', {texture: files[texture].replace(
            '||entry->extent.format!=NativeTextureFormat::rgba8||\n       entry->extent.sourceMip', '||\n       entry->extent.sourceMip', 1)}, True),
        ('an attachment without gpuCaptureTexture', {gx: files[gx] + '\nvoid planted(unsigned long long h,void* p){gpuCaptureCommit(h,p);}\n'}, True),
        ('a cache allocation with a literal 4-bit format', {texture: files[texture].replace(
            'const C3D_TexInitParams params{u16(e.paddedWidth),u16(e.paddedHeight),u8(e.mipCount-1),gpuFormat(e.format),GPU_TEX_2D,false};',
            'const C3D_TexInitParams params{u16(e.paddedWidth),u16(e.paddedHeight),u8(e.mipCount-1),GPU_ETC1,GPU_TEX_2D,false};', 1)}, True),
        ('placeWorldTexture given another texture', {texture: files[texture].replace(
            'placeWorldTexture(gpu,e.outputBytes)', 'placeWorldTexture(otherTexture,e.outputBytes)', 1)}, True),
        ('C3D_TexInitVRAM with a 4-bit format', {gx: files[gx] + planted % 'C3D_TexInitVRAM(&t,8,8,GPU_A4);'}, True),
        ('an allocator beside the copies', {RENDERER: files[RENDERER] + planted % 'void* p=vramMemAlign(64,16);(void)p;'}, True),
        ("an image in the meshes' place", {RENDERER: files[RENDERER].replace('twoEyes?nullptr:loan.take(t.bytes)', 'meshPlace.take(t.bytes)', 1)}, True),
        ('unit 1 reading ETC1 from VRAM', {RENDERER_RULE: files[RENDERER_RULE].replace('format!=GPU_ETC1 && ', '', 1)}, True),
        ('the kept draw without the rule', {RENDERER: files[RENDERER].replace('&&!unitReadsVideo(n,t->payload.value.fmt)', '&&false', 1)}, True),
        ('emit() without the rule', {RENDERER: '&&false'.join(files[RENDERER].rsplit('&&!unitReadsVideo(n,t->payload.value.fmt)', 1))}, True),
        ('emit() binding the copy', {RENDERER: files[RENDERER].replace('if(n==1&&linearOnly)view.data=linearOnly;', '', 1)}, True),
        ('a new target that keeps the images bound', {RENDERER_RULE: files[RENDERER_RULE].replace('applied.textureValid=applied.environmentValid=0;', 'applied.environmentValid=0;', 1)}, True),
        ('a draw right after the refraction copy', {RENDERER: files[RENDERER][:refraction] + files[RENDERER][refraction:].replace('forgetApplied();', '', 1)}, True),
        ('the same texts in comments', {gx: files[gx] + '\n// C3D_TexInitWithParams(&t,nullptr,{8,8,0,GPU_L4,GPU_TEX_2D,true}); vramAlloc(64);\n'}, False),
        ('a wide VRAM texture', {gx: files[gx] + planted % 'C3D_TexInitWithParams(&t,nullptr,{8,8,0,GPU_RGBA8,GPU_TEX_2D,true});'}, False))
    for label, change, must_find in controls:
        changed = {**files, **change}
        applied = all(changed[k] != files[k] for k in change)
        caught = bool(findings_for(changed))
        ok = applied and caught == must_find
        failed |= not ok
        output.append(f'negative control {"pass" if ok else "FAIL"}: {label} {"caught" if caught else "not flagged"}')
    output.append(f'vram-textures: {len(files)} files, {calls} texture allocations ({len(sites)} places reach VRAM: {", ".join(sites)}), '
                  f'{len(found)} counterexamples; {"pass" if not failed else "FAIL"}')
    status = 'fail' if failed else 'pass'
    print(json.dumps({'status': status, 'origin': 'static check of the source (no build, no console)', 'output': output}, indent=2))
    return 0 if status == 'pass' else 1


if __name__ == '__main__':
    raise SystemExit(main())
