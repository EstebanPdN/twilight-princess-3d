#!/usr/bin/env python3
"""Source gate of the pace and thread invariants (docs/INVARIANTS.md).

Each check names its row. It fails when a statement the invariant rests on is
gone, moved out of order, or a new site of a guarded kind appears that is not
in the judged lists below (add it there with the reason after reading it).

  I-PACE-7   fpcM_Management paints only on the painting tick with the paint's
             presentation frames, advances the fader on the other ticks, and
             enters the lists only on the drawing tick with the draw frames;
             the picture loop sets the roles in the order the host test runs.
  I-PACE-8   every logic tick runs the play scene's draw-phase logic once
             (dScnPly_Draw on the drawing tick, dScnPly_LogicOnlyDraw on the
             others), after deletions, creations and executes; deletion
             removes the actor's colliders first.
  I-PACE-9   the only depth peeks are the painting tick's (dComIfGd_peekZdata).
  I-PACE-10  the curtain freezes the fader only while warming; the release
             asks for the timing reset; the reset precedes the tick choice.
  I-LOAD-12  the hold's decision is CurtainLoadHold (host-tested); the overlap
             asks only in its fade-out wait.
  I-THR-4    the heap's mutators, process deletion and creation and vertex
             rewrites sync the worker, or (GX worker's builds only, Alpha 33
             heappublish, archiveretire, markretire) leave the memory untouched
             until the worker cannot read it; the picture's close syncs always.
             Checked as each build compiles the sites: with the native draw
             queue (DUSK_PICA_GAME_DRAW) and with the GX worker. Negative
             controls: THR4_MUTANTS.
  I-THR-14   no wait or join result is judged with R_SUCCEEDED/R_FAILED (the
             kernel's timeout 0x09401BFE passes them); no join through
             libctru's finished flag before a threadFree.
  I-THR-16   the mixer leaves core 2 only for a core whose thread ran beside
             the caller.
  I-THR-17   DVD completion is an atomic release store after the result is
             taken; sync() is an acquire load.
  I-THR-19   a thread's kernel handle is taken before the signal that lets it end.
  I-THR-20   session_record.hpp: the first final record claims the session and
             publishes its text before a bounded wait for the lock; the writer
             checks the flag under the lock and writes a final record published
             during its own write again; the GPU guard uses it for every record.
"""
import functools
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / 'Source'
failures = []
passed = []


@functools.lru_cache(maxsize=None)
def read(rel):
    return (SRC / rel).read_text(errors='replace')


def check(row, ok, what):
    (passed if ok else failures).append(f'{row}: {what}')


def body(text, signature):
    """The function after the first match of `signature` (regex), up to its closing brace
    in column 0 (the sources close every function there; brace counting fails on the
    #if/#else branches and IF_DUSK_BLOCK macros of the game code)."""
    m = re.search(signature, text)
    if not m:
        return None
    end = text.find('\n}', m.end())
    return None if end < 0 else text[m.end() - 1:end + 2]


def ordered(text, needles):
    """True when each needle occurs, in this order (first occurrence after the previous)."""
    at = 0
    for needle in needles:
        found = text.find(needle, at)
        if found < 0:
            return False
        at = found + len(needle)
    return True


@functools.lru_cache(maxsize=None)
def braced(text, signature):
    """Every match of `signature` (regex, up to its opening brace) with all up to the brace that closes it (no preprocessor lines inside)."""
    out = []
    for m in re.finditer(signature, text):
        depth, end = 1, m.end()
        while depth:
            depth += (text[end] == '{') - (text[end] == '}')
            end += 1
        out.append(text[m.start():end])
    return out


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


@functools.lru_cache(maxsize=None)
def runtime_paths():
    """Every 3DS runtime, game and JSystem source outside the host tests, relative to Source/."""
    files = [p for p in (SRC / 'platforms/3ds').rglob('*') if p.suffix in ('.cpp', '.hpp', '.h', '.c') and 'tests' not in p.parts]
    files += [p for base in ('src', 'libs/JSystem/src', 'libs/JSystem/include', 'include') for p in (SRC / base).rglob('*')
              if p.suffix in ('.cpp', '.h', '.hpp')]
    return tuple(sorted({str(p.relative_to(SRC)) for p in files}))


@functools.lru_cache(maxsize=None)
def matches(pattern, text):
    return len(re.findall(pattern, strip_comments(text)))


def sites(read_rel, pattern):
    """Relative paths (one entry per match) of `pattern` in the runtime sources, comments stripped."""
    found = []
    for rel in runtime_paths():
        found += [rel] * matches(pattern, read_rel(rel))
    return found


def decided(condition, native):
    """The value of a preprocessor condition in one of the two builds; None when it rests on anything else."""
    known = {'defined(DUSK_PICA_GAME_DRAW)': native, '!defined(DUSK_PICA_GAME_DRAW)': not native,
             'DUSK_TRANSLATOR': not native, '!DUSK_TRANSLATOR': native}
    terms = [known.get(term.strip()) for term in condition.split('&&')]
    return False if False in terms else True if all(terms) else None


@functools.lru_cache(maxsize=None)
def compiled(text, native):
    """`text` as one of the two builds compiles it: native draws with their own queue (DUSK_PICA_GAME_DRAW)
    or the GX worker (DUSK_TRANSLATOR). Every other condition, and what it holds, stays as written."""
    out = []
    blocks = []  # per open #if: None when it stays as written, else [one of its branches was taken, this one is]

    def keep(line):
        if all(block is None or block[1] for block in blocks):
            out.append(line)

    for line in text.split('\n'):
        m = re.match(r'\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)', line)
        if not m:
            keep(line)
            continue
        word, condition = m[1], strip_comments(m[2]).strip()
        if word in ('if', 'ifdef', 'ifndef'):
            value = decided({'if': '{}', 'ifdef': 'defined({})', 'ifndef': '!defined({})'}[word].format(condition), native)
            if value is None:
                keep(line)
            blocks.append(None if value is None else [value, value])
        elif blocks[-1] is None:
            keep(line)
            if word == 'endif':
                blocks.pop()
        elif word == 'endif':
            blocks.pop()
        else:
            taken = blocks[-1][0]
            value = not taken and (word == 'else' or decided(condition, native))
            blocks[-1] = None if value is None else [taken or value, value]
            if value is None:  # an #elif on something else, the first branch left: an #if of its own
                keep('#if ' + condition)
    return '\n'.join(out)


def thr4_sites(read_rel, native, check):
    """The game-thread sites of I-THR-4 as one build compiles them: each has the queued draws drawn, then changes memory."""
    def source(rel):
        return compiled(read_rel(rel), native)

    sync = 'syncDrawQueueOverlap' if native else 'syncGxOverlap'
    heap = source('libs/JSystem/src/JKernel/JKRHeap.cpp')
    manager = source('src/f_pc/f_pc_manager.cpp')
    deletor = source('src/f_pc/f_pc_deletor.cpp')
    model = source('libs/JSystem/src/J3DGraphAnimator/J3DModel.cpp')
    player = strip_comments(source('src/d/actor/d_a_player.cpp'))
    management = body(manager, r'void fpcM_Management\(fpcM_ManagementFunc i_preExecuteFn, fpcM_ManagementFunc i_postExecuteFn\) \{')

    # The heap's sync: DUSK_HEAP_OVERLAP_SYNC reaches the queue's hook with reason 1 (the native queue's with the memory that ends).
    call = (r'\\\n\s*syncDrawQueueBefore\(HeapMutation::mutation, this, \(u8\*\)\(block\), mStart, mEnd\)' if native else
            r'\\\n\s*dusk::native::syncGxHeapOverlap\(\{dusk::native::HeapMutation::mutation, this, block, __builtin_return_address\(0\)\}\)')
    check(heap.count('#define DUSK_HEAP_OVERLAP_SYNC(') == 1
          and re.search(r'#define DUSK_HEAP_OVERLAP_SYNC\(mutation, block\) ' + call + r'\n', heap) is not None
          and re.search(r'#define DUSK_HEAP_MUTATION\(operation, block\) do \{ \(void\)__atomic_fetch_add\(&duskNativeHeapEpoch, 1, __ATOMIC_RELAXED\); \\\n'
                        r'\s*DUSK_HEAP_OVERLAP_SYNC\(operation, block\); \} while \(0\)\n', heap) is not None,
          'DUSK_HEAP_MUTATION(operation, block) ends the array proofs (epoch) and syncs (DUSK_HEAP_OVERLAP_SYNC)')
    if native:
        ends = strip_comments(body(heap, r'void syncDrawQueueBefore\(HeapMutation mutation, JKRHeap\* heap, u8\* block, u8\* start, u8\* end\) \{') or '')
        check(re.fullmatch(r'\{\s*if \(mutation == HeapMutation::attach \|\| mutation == HeapMutation::detach \|\|\s*dusk::native::drawQueueOverlapHook == NULL\)\s*'
                           r'\{\s*return;\s*\}\s*if \(mutation == HeapMutation::free \|\| mutation == HeapMutation::resize\) \{\s*'
                           r'if \(block < start \|\| block >= end\) \{\s*return;\s*\}\s*const s32 size = heap->getSize\(block\);\s*start = block;\s*'
                           r'if \(size >= 0\) \{\s*end = block \+ size;\s*\}\s*\}\s*dusk::native::syncDrawQueueOverlap\(1, start, end\);\s*\}', ends) is not None,
              'the heap names the memory that ends: the block of a free or resize, else all that the heap holds (joining or leaving the tree ends none)')

    # The mutators.
    for sig, name, op, first in ((r'void JKRHeap::free\(void\* ptr\) \{', 'free', 'free, ptr', 'do_free(ptr);'),
                                 (r'void JKRHeap::freeTail\(\) \{', 'freeTail', 'freeTail, nullptr', 'do_freeTail();'),
                                 (r's32 JKRHeap::resize\(void\* ptr, u32 size\) \{', 'resize', 'resize, ptr', 'do_resize(ptr, size);'),
                                 (r'void JKRHeap::destroy\(\) \{', 'destroy', 'destroy, nullptr', 'do_destroy();')):
        b = strip_comments(body(heap, sig) or '')
        mark = f'DUSK_HEAP_MUTATION({op});'
        check(b.count(mark) == 1 and b.count('do_') == 1 and ordered(b, [mark, first]),
              f'JKRHeap::{name} syncs the worker before the memory changes')
    b = strip_comments(body(heap, r'void JKRHeap::freeAll\(\) \{') or '')
    check(re.search(r'#if defined\(DUSK_TARGET_3DS\)\s*if \(this == duskNativeWorkerBlindHeap\) \{\s*'
                    r'\(void\)__atomic_fetch_add\(&duskNativeHeapEpoch, 1, __ATOMIC_RELAXED\);\s*do_freeAll\(\);\s*return;\s*\}\s*#endif\s*'
                    r'DUSK_HEAP_MUTATION\(freeAll, nullptr\);\s*do_freeAll\(\);\s*\}$', b) is not None,
          'JKRHeap::freeAll syncs the worker before the memory changes (except the named worker-blind heap, by design)')
    dtor = strip_comments(body(heap, r'JKRHeap::~JKRHeap\(\) \{') or '')
    check(ordered(dtor, ['DUSK_HEAP_OVERLAP_SYNC(detach, nullptr);', 'HeapTreeLock tree;', 'mChildTree.getParent()->removeChild(&mChildTree);']),
          'JKRHeap::~JKRHeap syncs the worker, then leaves the tree under the tree lock')

    # A heap joins the tree: after a sync, or (heappublish) fully built, under the tree lock the worker's walk takes.
    ctor = strip_comments(body(heap, r'JKRHeap::JKRHeap\(void\* data, u32 size, JKRHeap\* parent, bool errorFlag, bool deferPublication\)[^{]*\{') or '')
    check(re.search(r'#if defined\(DUSK_TARGET_3DS\)\s*if \(!deferPublication\) \{\s*DUSK_HEAP_OVERLAP_SYNC\(attach, data\);\s*'
                    r'publishChildHeap\(parent\);\s*\}\s*#else', ctor) is not None
          and 'appendChild(' not in ctor and ctor.count('publishChildHeap(parent);') == 2,
          'a heap joins the tree after a sync unless its publication is deferred')
    publish = strip_comments(body(heap, r'void JKRHeap::publishChildHeap\(JKRHeap\* parent\) \{') or '')
    check(ordered(publish, ['#if defined(DUSK_TARGET_3DS)', 'HeapTreeLock tree;', '#endif', 'parent->mChildTree.appendChild(&mChildTree);']),
          'publishChildHeap appends the heap under the tree lock')
    readers_locked = all(re.search(r'^\{\s*#if defined\(DUSK_TARGET_3DS\)\s*HeapTreeLock tree;\s*#endif', strip_comments(body(heap, sig) or '')) is not None
                         for sig in (r'JKRHeap\* JKRHeap::findFromRoot\(void\* ptr\) \{', r'JKRHeap\* JKRHeap::find\(void\* memory\) const \{',
                                     r'JKRHeap\* JKRHeap::findAllHeap\(void\* ptr\) const \{'))
    recursion = strip_comments(body(heap, r'JKRHeap\* JKRHeap::findInHeapTree\(void\* memory\) const \{') or '') + \
        strip_comments(body(heap, r'JKRHeap\* JKRHeap::findInAllHeaps\(void\* ptr\) const \{') or '')
    check(readers_locked and recursion and 'HeapTreeLock' not in recursion and not re.search(r'->find(?:AllHeap)?\(', recursion),
          'the tree walks (findFromRoot, find, findAllHeap: the worker\'s array proofs) hold the tree lock for the whole walk')

    # Process deletion and creation.
    check(management is not None
          and ordered(strip_comments(management), ['cAPIGph_Painter();', 'if (duskNativePainterDone) duskNativePainterDone();',
                                                   'fpcDt_HandleWithNativeGx();', 'fpcCt_Handler()', 'fpcEx_Handler('])
          and re.search(r'#if defined\(DUSK_TARGET_3DS\)\s*fpcDt_HandleWithNativeGx\(\);\s*#else\s*fpcDt_Handler\(\);\s*#endif', management) is not None
          and (native or re.search(rf'if \(g_fpcCtTg_Queue\.mSize != 0\) dusk::native::{sync}\(3\);\s*#endif\s*if \(!fpcCt_Handler\(\)\)', management) is not None),
          'process deletion goes through fpcDt_HandleWithNativeGx' + ('' if native else '; creation syncs first when one is pending'))
    handle = strip_comments(body(deletor, r'void fpcDt_HandleWithNativeGx\(\)\{') or '')
    # The native queue is asked by the heaps, for the memory that a deletion ends: what a deletion or a creation changes
    # besides, no record reads (borrowed_memory).
    asks = '' if native else rf'    if\(g_fpcDtTg_Queue\.mSize\)dusk::native::{sync}\(2\);\n'
    tail = re.search(rf'\n{asks}    fpcDt_Handler\(\);\n\}}$', handle)
    early = handle[:tail.start()] if tail else ''
    # Only the GX worker's build leaves due ground marks undeleted (markretire).
    marks = r'if\(false\)\{' if native else \
        r'if\(g_fpcDtTg_Queue\.mSize&&features::on\(features::More::markRetire\)&&gxGameThreadOverlap\(\)\)\{'
    check(tail is not None and re.match(r'\{\s*using namespace dusk::native;\s*' + marks, early) is not None
          and not re.search(r'\b(?:fpcDt_Handler|fpcDtTg_Do|fpcDt_deleteMethod|fpcBs_Delete|JKRFree\w*|free|delete)\b', early)
          and early.count('return;') == 1 and 'while(node&&isMark(deleteTag(node)))node=node->mpNextNode;' in early
          and 'else {timer=gxRetiredMark;hasRetiredMarks=true;}' in early,
          'process deletion ' + ('leaves no mark undeleted' if native else
                                 'syncs first when one is pending; only a queue of ground marks is left undeleted (markretire)'))

    # Vertex rewrites, and the player's animation cache (the allocation changes the lists of the heap that the GX worker
    # walks; what a native record reads is allocated already).
    asks = (r'for \(const auto& pair : mVertexBuffer\.nativeArrays\(\)\.pair\) \{\s*for \(void\* array : pair\) \{\s*if \(array != NULL\) \{\s*'
            r'dusk::native::syncDrawQueueOverlap\(4, array, \(u8\*\)array \+ 1\);\s*\}\s*\}\s*\}' if native else rf'dusk::native::{sync}\(4\);')
    check(re.search(rf'if \(calcWaitMode != dNativeLogic::On \|\| !first\) \{{\s*{asks}', strip_comments(model)) is not None
          and 'const bool first = mNativeCalcSerial != sNativePaintSerial && mUnkCalc1 == NULL && mUnkCalc2 == NULL;' in model,
          'a model calc that rewrites vertex arrays syncs (except its first calc after the painter in calcwait=on: the other array of the pair)')
    if not native:
        check(re.search(rf'dusk::native::{sync}\(1\);\s*if \(void\* arena = JKRAllocFromHeap\(heap, anmCacheBytes, -32\)\)', player) is not None
              and re.search(rf'dusk::native::{sync}\(1\);\s*if \(void\* buffer = JKRAllocFromHeap\(heap, bufferSize, -32\)\)', player) is not None,
              "the player's animation cache syncs before its two allocations")

    # A sync that goes, or a new one, is read here first. d_a_mant.cpp has none in the native build: its draw copies the vertices.
    player_cache = ['src/d/actor/d_a_player.cpp'] * 2
    processes = ['src/f_pc/f_pc_deletor.cpp', 'src/f_pc/f_pc_manager.cpp']
    judged = ['libs/JSystem/src/J3DGraphAnimator/J3DModel.cpp', 'libs/JSystem/src/JKernel/JKRHeap.cpp',
              'platforms/3ds/runtime/native_queue_sync.hpp'] if native else \
        ['libs/JSystem/src/J3DGraphAnimator/J3DModel.cpp', 'platforms/3ds/runtime/gx_heap_overlap.hpp',
         'platforms/3ds/runtime/gx_worker_sync.hpp', 'src/d/actor/d_a_mant.cpp', *player_cache, *processes]
    check(sites(read_rel, rf'\b{sync}\(') == judged, 'the sync sites are exactly the judged ones')


def drains_every_time(header):
    """Queue::sync of a queue header: the finish budget only waits for the worker before the drain."""
    at = header.find('    void sync(SyncCause cause=SyncCause::other,unsigned finishBudgetMicroseconds=0){')
    sync = strip_comments(header[at:header.find('\n    }', at) + 6]) if at >= 0 else ''
    return re.search(r'if\(owned_\.load\(std::memory_order_relaxed\)&&!consuming\(\)\)\[\[unlikely\]\]\{\s*'
                     r'if\(cause==SyncCause::frameEnd&&finishBudgetMicroseconds\)waitForPictureWorker\(finishBudgetMicroseconds\);\s*drain\(cause\);\s*\}', sync) \
        is not None and sync.count('return') == 0


def borrowed_memory(read_rel, check):
    """Which queued records read the game's own memory, and what gives back anything else a record names."""
    draw_path = 'platforms/3ds/native/game_draw.cpp'
    draw = strip_comments(read_rel(draw_path))
    queue = strip_comments(read_rel('platforms/3ds/runtime/native_queue.cpp'))
    assets = strip_comments(read_rel('platforms/3ds/native/game_assets.cpp'))
    check(re.fullmatch(r'\{\s*const auto behind=\[&\]\(std::uint32_t at\)\{return head_>=at\?head_-at:capacity_-at\+head_;\};\s*return behind\(consumed\)<=behind\(end\);\s*\}',
                       body(queue, r'bool Queue::drawn\(std::uint32_t end,std::uint32_t consumed\)const\{') or '') is not None
          and ordered(body(queue, r'bool Queue::borrowing\(const void\* from,const void\* to\)\{') or '',
                      ['if(!loanCount_)return false;', 'consumed=tail.load(std::memory_order_acquire);', 'if(first>=loan.to||loan.from>=end)++n;',
                       'else if(drawn(loan.end,consumed))loan=loans_[--loanCount_];', 'else return true;', 'return false;'])
          and ordered(body(queue, r'void Queue::borrowed\(const void\* from,const void\* to\)\{') or '',
                      ['if(known.from==loan.from&&known.to==loan.to){known.end=head_;return;}', 'if(loanCount_<loans_.size()){loans_[loanCount_++]=loan;return;}',
                       'last={std::min(last.from,loan.from),std::max(last.to,loan.to),head_};'])
          and queue.count('loanCount_=0;') == 3
          and 'setDrawQueue(queueNativeDrawRecord,syncDrawQueue,+[](const void* from,const void* to){drawqueue::queue().borrowed(from,to);});' in
          strip_comments(read_rel('platforms/3ds/runtime/native_pass_ctru.cpp')),
          "Queue::borrowing is the rule Tools/3ds/test_native_queue.py proves, and the engine's `borrowed` reaches it")
    # The two things a record holds of the game's memory, both written by GameDraw::prepare: the arrays of a deformed
    # model, and the image of a warped unit, whose address UnitWarp keeps as bytes among a slot's uniforms (a slot that
    # repeats has the warp of the one before it in the same record). GameDraw::preparePlain's records have neither: no
    # deformed model comes there, and what writes its slots (J3DNativePlain.h) writes no warp.
    pointers = [m[0] for path in QUEUED_RECORDS for record in braced(strip_comments(read_rel(path)), r'struct (?:Queued|Line)\w+ ?\{')
                for m in re.finditer(r'[\w:]+\s*(?:const\s*)?\*\s*\w+|std::span<|std::string_view', record)]
    drawer = strip_comments(read_rel('platforms/3ds/native/game_draw.hpp'))
    prepare = draw[draw.find('GameDraw::Prepared GameDraw::prepare'):]
    plain = body(draw, r'std::size_t GameDraw::preparePlain\([^{]*\)\{') or ''
    writer = strip_comments(read_rel('libs/JSystem/src/J3DGraphAnimator/J3DNativePlain.h'))
    check(pointers == ['Model* model'] and len(re.findall(r'std::memcpy\(at,&deformed,sizeof deformed\)', draw)) == 1
          and 'bool deforming()const{return deformed.positions!=nullptr;}' in drawer
          and 'if(data&&bytes){from=std::min(from,at);to=std::max(to,at+bytes);}' in drawer and 'const Borrowed& borrowed()const{return lent;}' in drawer
          and [rel for rel in runtime_paths() if '/native/' in rel and re.search(r'std::byte,\s*sizeof\((?:const\s+)?void\s*\*\)', strip_comments(read_rel(rel)))]
          == ['platforms/3ds/native/contracts.hpp']
          and len(re.findall(r'\blent=\{\};', draw)) == 2 and draw.count('lent.add(') == 3
          and ordered(plain, ['||deformed.positions||', ')return 0;', 'lent={};', 'return std::size_t(at-record);'])
          and writer.count('warpCount') == 1 and 'head.lit = head.samplerMask = head.warpCount = head.alphaLit = head.alphaAmbient = 0;' in writer
          and ordered(prepare, ['lent={};', 'if(submitting){', 'produced=repeats?pose(n,nullptr):binding->producer(instance,n,u,binding->user);',
                                'if(!repeats)for(unsigned w=0;w<u.warpCount;++w){', 'const auto image=u.warps[w].image();',
                                'lent.add(image.texels.data(),image.texels.size());', 'written=packed::pack(', 'std::memcpy(at,&deformed,sizeof deformed)',
                                'lent.add(deformed.positions,3*sizeof(float)*deformed.positionCount);', 'lent.add(deformed.normals,3*sizeof(float)*deformed.normalCount);'])
          and re.search(r'\}else\{\s*\+\+queueStats\.queued;\s*if\(const auto& lent=nativeDraw\.borrowed\(\);queueBorrowed&&lent\.to\)\s*'
                        r'queueBorrowed\(reinterpret_cast<const void\*>\(lent\.from\),reinterpret_cast<const void\*>\(lent\.to\)\);\s*\}\s*parts\+=', draw) is not None,
          "a record's only pointers are its model, a deformed model's arrays and a warp's image, and the queue is told the memory of the last two")
    # What a record names besides: models, images. Their owners drain the queue before they give one back.
    check(re.match(r'\{\s*if\(beforeUnload\)beforeUnload\(\);\s*if\(!asset->model\.unload\(\)\)return false;', body(assets, r'bool GameAssets::unloadAsset\(Asset\* asset\)\{') or '') is not None
          and 'nativeAssets.beforeUnload=sync;' in (body(draw, r'void setDrawQueue\([^{]*\)\{') or '')
          and 'if(p->texture){flatDrain();nativeRenderer.release(p->texture);}' in (body(draw, r'void forgetPainted\(const void\* identity\)\{') or ''),
          'a model is unloaded, and a painted image given back, only after the queue is drained')


# Where the queued records' structures (Queued..., and the lines' Line...) are defined.
QUEUED_RECORDS = ('platforms/3ds/native/game_draw.hpp', 'platforms/3ds/native/game_draw.cpp', 'platforms/3ds/native/foliage.cpp', 'platforms/3ds/native/sky.cpp',
                  'platforms/3ds/native/lines.hpp')


def thr4_native_queue(read_rel, check):
    """What the native draw queue's syncs rest on (native_queue.hpp, native_queue_ctru.cpp)."""
    path = 'platforms/3ds/runtime/native_queue_ctru.cpp'
    queue = strip_comments(read_rel(path))
    header = read_rel('platforms/3ds/runtime/native_queue.hpp')
    startup = strip_comments(compiled(read_rel('platforms/3ds/runtime/game_startup.cpp'), True))

    check('inline void syncDrawQueueOverlap(int reason,const void* from,const void* to){if(const auto hook=drawQueueOverlapHook)hook(reason,from,to);}' in
          strip_comments(read_rel('platforms/3ds/runtime/native_queue_sync.hpp')), 'syncDrawQueueOverlap calls the queue\'s hook')
    check(re.fullmatch(r'\{\s*auto& q=queue\(\);\s*'
                       r'if\(!threadRunning\|\|OSGetCurrentThread\(\)!=gameRecord\|\|drawqueue::Queue::consuming\(\)\|\|!q\.busy\(\)\)return;\s*'
                       r'if\(!q\.borrowing\(from,to\)&&!overlapSyncAlways\)\{\+\+overlapsPassed;return;\}\s*\+\+overlapsStopped;\s*'
                       r'q\.sync\(reason==1\?drawqueue::SyncCause::heap:drawqueue::SyncCause::other\);\s*\}',
                       body(queue, r'void overlapSync\(int reason,const void\* from,const void\* to\)\{') or '') is not None
          and 'bool busy()const{return owned_.load(std::memory_order_relaxed);}' in header,
          'the hook (overlapSync) passes through only without a worker, off the game thread, while drawing a queued record, with nothing queued, '
          'or when no queued record still to be drawn reads some of the memory that ends')
    borrowed_memory(read_rel, check)
    check(sites(read_rel, r'\bdrawQueueOverlapHook\s*=(?!=)') == [path] * 2
          and 'drawQueueOverlapHook=overlapSync;' in (body(queue, r'bool startDrawQueue\(bool threaded,void\* storage,std::size_t bytes\)\{') or '')
          and ordered(startup, ['startDrawQueue(', 'installNativeDrawQueue();'])
          and ordered(body(queue, r'void stopDrawQueue\(\)\{') or '', ['q.sync();', 'drawQueueOverlapHook=nullptr;', 'q.stop();']),
          'the hook is there before the first record is queued, and goes only after the last sync')
    check(drains_every_time(header), "the close's finish budget only waits for the worker before the drain (Queue::sync drains every time)")

    # The picture: an overlap from the painter's end to the close, both without a condition.
    check(re.fullmatch(r'\{\s*auto& q=queue\(\);\s*if\(q\.mode\(\)==drawqueue::Mode::off\)\{syncDrawQueue\(\);return;\}\s*'
                       r'q\.sync\(drawqueue::SyncCause::frameEnd,threadRunning\?24000:0\);\s*\}',
                       body(queue, r'void finishDrawQueuePicture\(\)\{') or '') is not None
          and re.search(r';\s*finishDrawQueuePicture\(\);', startup) is not None
          and ordered(startup, ['for(unsigned tick=0;tick<ticks;++tick){', 'fapGm_Execute();', 'previousTicks=ticks;', 'finishDrawQueuePicture();']),
          "the picture's close syncs unconditionally after its ticks (finishDrawQueuePicture)")
    check(re.search(r'if\(threadRunning&&q\.beginOverlap\(presentation::paired&&presentation::ahead\)\)return;\s*q\.sync\(drawqueue::SyncCause::frameEnd\);',
                    body(queue, r'void drawQueuePainterEnd\(\)\{') or '') is not None
          and re.match(r'\{\s*using namespace dusk::native;\s*drawQueuePainterEnd\(\);',
                       body(startup, r'extern "C" void duskNativePainterDone\(\)\{') or '') is not None
          and sites(read_rel, r'(?<!void )\bdrawQueuePainterEnd\(\);') == ['platforms/3ds/runtime/game_startup.cpp'],
          "the painter's end leaves records only to a running worker (drawQueuePainterEnd), else it syncs")

    # The ways round a sync below need the GX worker's picture-start collectors and overlap test: its file installs them.
    cmake = read_rel('platforms/3ds/CMakeLists.txt')
    linked = re.search(r'set\(dusk_native_executable_sources\n(.*?)\)', cmake, re.S)
    check(linked is not None and 'native_queue_ctru.cpp' in linked[1] and 'gx_' not in linked[1]
          and 'if(DUSK_NATIVE_ONLY)\n    set(dusk_render_executable_sources ${dusk_native_executable_sources})\nelse()' in cmake
          and 'RetirementHook=' not in startup and 'PublicationHook=' not in startup,
          'the native build installs no publication or retirement hook: there every site syncs')


def thr4_gx_worker(read_rel, check):
    """What the GX worker's syncs rest on, and the memory it leaves untouched instead (Alpha 33, More switches)."""
    overlap_hpp = read_rel('platforms/3ds/runtime/gx_heap_overlap.hpp')
    worker = read_rel('platforms/3ds/runtime/gx_worker_ctru.cpp')
    startup = compiled(read_rel('platforms/3ds/runtime/game_startup.cpp'), False)
    exp_heap = read_rel('libs/JSystem/src/JKernel/JKRExpHeap.cpp')
    archive = read_rel('libs/JSystem/src/JKernel/JKRArchivePub.cpp')

    # The heap's sync reaches gxOverlapSync(1) (the worker's hook, traced or not) or syncGxOverlap(1) (no hook).
    sync_heap = body(overlap_hpp, r'inline void syncGxHeapOverlap\(const HeapOverlapSite& site\)\{')
    check(sync_heap is not None and re.fullmatch(r'\{\s*if\(const auto hook=gxHeapOverlapHook\)hook\(site\);\s*else syncGxOverlap\(1\);\s*\}',
                                                 strip_comments(sync_heap)) is not None,
          'syncGxHeapOverlap calls the heap hook, else syncGxOverlap(1)')
    report = body(worker, r'void reportHeapOverlap\(const HeapOverlapSite& site\)\{')
    report_code = strip_comments(report or '')
    check(report is not None and 'if(!trace){gxOverlapSync(1);return;}' in report_code and report_code.count('gxOverlapSync(1);') == 2
          and report_code.count('return') == 1 and ordered(report_code, ['if(!trace){gxOverlapSync(1);return;}', 'gxOverlapSync(1);', 'OSReport(']),
          'the heap hook (reportHeapOverlap) syncs with reason 1 on its traced and untraced paths')
    check(sites(read_rel, r'\bgxHeapOverlapHook\s*=(?!=)') == ['platforms/3ds/runtime/gx_worker_ctru.cpp']
          and 'gxHeapOverlapHook=reportHeapOverlap;' in worker, 'the heap hook is set only to reportHeapOverlap')
    check('if(!queue.overlapping()||!threadRunning||OSGetCurrentThread()!=gameRecord||gxworker::Queue::consuming())return;' in worker,
          'gxOverlapSync passes through only off the game thread, without overlap, or while drawing a queued shape')

    # Fresh child heaps (heappublish).
    check(sites(read_rel, r'\bappendChild\(&mChildTree\)') == ['libs/JSystem/src/JKernel/JKRHeap.cpp'],
          'publishChildHeap is the only place a heap joins the tree')
    create = strip_comments(body(exp_heap, r'JKRExpHeap\* JKRExpHeap::create\(u32 size, JKRHeap\* parent, bool errorFlag\) \{') or '')
    check(ordered(create, ['u8* memory = (u8*)JKRAllocFromHeap(parent, alignedSize, 0x10);',
                           'const bool deferPublication = dusk::native::publishFreshHeapWithoutGxDrain();',
                           'JKRExpHeap(dataPtr, alignedSize - expHeapSize, parent, errorFlag, deferPublication);',
                           'newHeap->field_0x6e = false;', 'if (deferPublication) newHeap->publishChildHeap(parent);', 'return newHeap;'])
          and sites(read_rel, r'publishFreshHeapWithoutGxDrain\(\)') == ['libs/JSystem/src/JKernel/JKRExpHeap.cpp', 'platforms/3ds/runtime/gx_heap_overlap.hpp']
          and sites(read_rel, r'errorFlag, deferPublication\)') == ['libs/JSystem/src/JKernel/JKRExpHeap.cpp'] * 2
          and sites(read_rel, r'\bpublishChildHeap\(') == ['libs/JSystem/include/JSystem/JKernel/JKRHeap.h', 'libs/JSystem/src/JKernel/JKRExpHeap.cpp']
          + ['libs/JSystem/src/JKernel/JKRHeap.cpp'] * 3,
          'a deferred heap is published only by JKRExpHeap::create, from a fresh block, once its allocator is built')
    admit = strip_comments(body(worker, r'bool admitFreshHeapPublication\(\)\{') or '')
    check(admit.startswith('{\n    if(!onOverlappingGameThread()||!features::on(features::More::heapPublish))return false;')
          and sites(read_rel, r'\bgxFreshHeapPublicationHook\s*=(?!=)') == ['platforms/3ds/runtime/gx_worker_ctru.cpp']
          and 'gxFreshHeapPublicationHook=admitFreshHeapPublication;' in worker,
          'publication without a sync only on the overlapping game thread, behind heappublish')

    # Archive blocks (archiveretire): a cleared entry is either freed (JKRHeap::free syncs) or kept alive, unchanged,
    # until collectGxArchiveRetirements frees it through JKRHeap::free.
    check(re.search(r'#if defined\(DUSK_TARGET_3DS\)\s*if \(!dusk::native::retireArchiveBlock\(mHeap, JKAR_DATA\(fileEntry\)\)\)\s*#endif\s*'
                    r'JKRFreeToHeap\(mHeap, JKAR_DATA\(fileEntry\)\);', archive) is not None
          and sites(read_rel, r'\bretireArchiveBlock\(') == ['libs/JSystem/src/JKernel/JKRArchivePub.cpp', 'platforms/3ds/runtime/gx_heap_overlap.hpp'],
          'an archive block is freed unless it is retired (removeResourceAll, the only retirement site)')
    queue_retire = strip_comments(body(startup, r'bool queueArchiveRetirement\(JKRHeap\* heap,void\* block\)\{') or '')
    collect = strip_comments(body(startup, r'void collectGxArchiveRetirements\(\)\{') or '')
    check(queue_retire.startswith('{\n    if(!gxGameThreadOverlap()||!features::on(features::More::archiveRetire)||!heap||!block)return false;')
          and 'free(' not in queue_retire and 'retiredArchiveBlocks[retiredArchiveCount++]={heap,block};' in queue_retire
          and sites(read_rel, r'\bgxArchiveRetirementHook\s*=(?!=)') == ['platforms/3ds/runtime/game_startup.cpp']
          and 'gxArchiveRetirementHook=queueArchiveRetirement;' in startup
          and 'heap->free(block);' in collect and collect.count('free(') == 1,
          'a retired archive block is only recorded, and released later through JKRHeap::free')
    check(sites(read_rel, r'(?<!void )\bfpcDt_Handler\(\)') == ['src/f_pc/f_pc_deletor.cpp', 'src/f_pc/f_pc_manager.cpp']
          and sites(read_rel, r'\bfpcDtTg_Do\b') == ['include/f_pc/f_pc_delete_tag.h', 'src/f_pc/f_pc_delete_tag.cpp', 'src/f_pc/f_pc_deletor.cpp',
                                                     'src/f_pc/f_pc_deletor.cpp'],
          'deletions run only in fpcDt_Handler and fpcDt_CollectMarksAfterGpu')

    # Released past the fence: the collectors run at the picture's start (after the previous close drained the
    # queue, before this picture's painter can begin an overlap) and at shutdown after the worker stopped.
    loop_order = ['previousTicks=ticks;', 'gxworker::queue().sync(gxworker::SyncCause::frameEnd,workerFinishBudget);']
    check(re.search(r';\s*gxworker::queue\(\)\.sync\(gxworker::SyncCause::frameEnd,workerFinishBudget\);', strip_comments(startup)) is not None
          and ordered(startup, loop_order),
          "the picture's close syncs unconditionally after its ticks")
    check(drains_every_time(read_rel('platforms/3ds/runtime/gx_worker.hpp')),
          "the close's finish budget only waits for the worker before the drain (Queue::sync drains every time)")
    check(ordered(startup, ['const bool lockPicture=', 'if(!platformBeginGpuFrame(', 'collectGxArchiveRetirements();', 'fpcDt_CollectMarksAfterGpu();',
                            'for(unsigned tick=0;tick<ticks;++tick){', 'fapGm_Execute();', *loop_order])
          and ordered(startup, ['reportGxWorker(true);stopGxWorker();', 'platformCompleteGpu(', 'collectGxArchiveRetirements();', 'fpcDt_CollectMarksAfterGpu();'])
          and sites(read_rel, r'(?<!void )\bcollectGxArchiveRetirements\(\);') == ['platforms/3ds/runtime/game_startup.cpp'] * 2
          and sites(read_rel, r'(?<!void )\bfpcDt_CollectMarksAfterGpu\(\);') == ['platforms/3ds/runtime/game_startup.cpp'] * 2,
          'retired blocks and marks are released only at the picture start before its ticks, and at shutdown after the worker stopped')
    check('overlap=queue.beginOverlap();' in (body(startup, r'void painterDoneBody\(\)\{') or '')
          and sites(read_rel, r'\.beginOverlap\(') == ['platforms/3ds/runtime/game_startup.cpp', 'platforms/3ds/runtime/native_queue_ctru.cpp'],
          "an overlap begins only at the painter's end (painterDoneBody, drawQueuePainterEnd: inside a tick)")


def thr4_checks(read_rel):
    """I-THR-4 (docs/INVARIANTS.md): the thread that draws never reads memory the game thread is changing.

    Two builds, two queues, the same sites. With native draws (DUSK_PICA_GAME_DRAW) every site has the
    native draw queue drawn first (syncDrawQueueOverlap). With the GX worker it does the same
    (syncGxOverlap), or since Alpha 33, behind a More switch, it leaves the memory untouched until a point
    where the worker provably reads nothing of it: a fresh child heap joins the tree under the tree lock the
    worker's walk takes; archive blocks and due ground marks are released at the next picture's start, after
    the previous picture's close drained the queue and before the next painter can begin an overlap."""
    out = []

    def add(queue):
        return lambda ok, what: out.append((bool(ok), f'{queue}: {what}'))
    for native, queue, mechanism in ((True, 'native queue', thr4_native_queue), (False, 'GX worker', thr4_gx_worker)):
        thr4_sites(read_rel, native, add(queue))
        mechanism(read_rel, add(queue))
    return out


# Negative controls: each mutant breaks one statement the I-THR-4 proof rests on; a check that holds must fail on it.
THR4_MUTANTS = (
    # The heap's sites, common to both builds.
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '    DUSK_HEAP_MUTATION(free, ptr);\n    do_free(ptr);', '    do_free(ptr);\n    DUSK_HEAP_MUTATION(free, ptr);'),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '    DUSK_HEAP_MUTATION(freeTail, nullptr);\n', ''),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '    DUSK_HEAP_MUTATION(freeAll, nullptr);\n', ''),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '    DUSK_HEAP_MUTATION(destroy, nullptr);\n', ''),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '    if (this == duskNativeWorkerBlindHeap) {', '    if (this != nullptr) {'),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '    DUSK_HEAP_MUTATION(resize, ptr);\n', ''),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '    DUSK_HEAP_OVERLAP_SYNC(operation, block); } while (0)', '    } while (0)'),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '            DUSK_HEAP_OVERLAP_SYNC(attach, data);\n', ''),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '    DUSK_HEAP_OVERLAP_SYNC(detach, nullptr);\n', ''),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', 'void JKRHeap::publishChildHeap(JKRHeap* parent) {\n#if defined(DUSK_TARGET_3DS)\n    HeapTreeLock tree;\n',
     'void JKRHeap::publishChildHeap(JKRHeap* parent) {\n#if defined(DUSK_TARGET_3DS)\n'),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', 'JKRHeap* JKRHeap::find(void* memory) const {\n#if defined(DUSK_TARGET_3DS)\n    HeapTreeLock tree;\n',
     'JKRHeap* JKRHeap::find(void* memory) const {\n#if defined(DUSK_TARGET_3DS)\n'),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '            publishChildHeap(parent);\n        }\n#else\n', '            parent->mChildTree.appendChild(&mChildTree);\n        }\n#else\n'),
    # The other sites, common to both builds and then each one's own branch.
    ('src/f_pc/f_pc_manager.cpp', '                fpcDt_HandleWithNativeGx();', '                fpcDt_Handler();'),
    ('libs/JSystem/src/J3DGraphAnimator/J3DModel.cpp', '        if (calcWaitMode != dNativeLogic::On || !first) {', '        if (calcWaitMode != dNativeLogic::On) {'),
    ('libs/JSystem/src/J3DGraphAnimator/J3DModel.cpp', '        const bool first = mNativeCalcSerial != sNativePaintSerial && mUnkCalc1 == NULL && mUnkCalc2 == NULL;',
     '        const bool first = mUnkCalc1 == NULL && mUnkCalc2 == NULL;'),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '    syncDrawQueueBefore(HeapMutation::mutation, this, (u8*)(block), mStart, mEnd)\n', '    ((void)HeapMutation::mutation)\n'),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '    dusk::native::syncDrawQueueOverlap(1, start, end);\n', '    dusk::native::syncDrawQueueOverlap(1, start, start + 1);\n'),
    ('libs/JSystem/src/JKernel/JKRHeap.cpp', '    dusk::native::syncGxHeapOverlap({dusk::native::HeapMutation::mutation, this, block, __builtin_return_address(0)})\n',
     '    ((void)dusk::native::HeapMutation::mutation)\n'),
    ('src/f_pc/f_pc_deletor.cpp', '    if(g_fpcDtTg_Queue.mSize)dusk::native::syncGxOverlap(2);\n', ''),
    ('src/f_pc/f_pc_deletor.cpp', '    if(false){\n', '    if(g_fpcDtTg_Queue.mSize){\n'),
    ('src/f_pc/f_pc_deletor.cpp', '                else {timer=gxRetiredMark;hasRetiredMarks=true;}', '                else {fpcDt_Handler();}'),
    ('src/f_pc/f_pc_deletor.cpp', '        while(node&&isMark(deleteTag(node)))node=node->mpNextNode;\n', ''),
    ('src/f_pc/f_pc_manager.cpp', '            if (g_fpcCtTg_Queue.mSize != 0) dusk::native::syncGxOverlap(3);\n', ''),
    ('libs/JSystem/src/J3DGraphAnimator/J3DModel.cpp', '                        dusk::native::syncDrawQueueOverlap(4, array, (u8*)array + 1);\n', ''),
    ('libs/JSystem/src/J3DGraphAnimator/J3DModel.cpp', '            dusk::native::syncGxOverlap(4);\n', ''),
    ('src/d/actor/d_a_player.cpp', '\n            dusk::native::syncGxOverlap(1);\n', '\n'),
    ('src/d/actor/d_a_player.cpp', '\n    dusk::native::syncGxOverlap(1);\n', '\n'),
    ('src/d/actor/d_a_mant.cpp', '    dusk::native::syncGxOverlap(4);\n', ''),
    # The native draw queue.
    ('platforms/3ds/runtime/native_queue_sync.hpp', 'if(const auto hook=drawQueueOverlapHook)hook(reason,from,to);', '(void)reason,(void)from,(void)to;'),
    ('platforms/3ds/runtime/native_queue_ctru.cpp', '||drawqueue::Queue::consuming()||!q.busy())return;', '||drawqueue::Queue::consuming()||!q.overlapping())return;'),
    ('platforms/3ds/runtime/native_queue_ctru.cpp', '    q.sync(reason==1?drawqueue::SyncCause::heap:drawqueue::SyncCause::other);\n', '    if(reason==1)q.sync(drawqueue::SyncCause::heap);\n'),
    ('platforms/3ds/runtime/native_queue_ctru.cpp', '    if(!q.borrowing(from,to)&&!overlapSyncAlways){++overlapsPassed;return;}', '    if(!overlapSyncAlways){++overlapsPassed;return;}'),
    ('platforms/3ds/runtime/native_queue.cpp', '{known.end=head_;return;}', '{known.end=tail_;return;}'),
    ('platforms/3ds/runtime/native_queue.cpp', '        else if(drawn(loan.end,consumed))loan=loans_[--loanCount_];\n', '        else if(consumed>=loan.end)loan=loans_[--loanCount_];\n'),
    ('platforms/3ds/runtime/native_pass_ctru.cpp', ',+[](const void* from,const void* to){drawqueue::queue().borrowed(from,to);}', ''),
    ('platforms/3ds/native/game_draw.cpp', '            if(const auto& lent=nativeDraw.borrowed();queueBorrowed&&lent.to)\n', '            if(const auto& lent=nativeDraw.borrowed();queueBorrowed&&!queueStats.queued)\n'),
    ('platforms/3ds/native/game_draw.cpp', '            lent.add(image.texels.data(),image.texels.size());\n', ''),
    ('platforms/3ds/native/game_draw.cpp', '        lent.add(deformed.normals,3*sizeof(float)*deformed.normalCount);\n', ''),
    ('platforms/3ds/native/game_draw.cpp', '||!externalOpen||deformed.positions||dissolve.image||', '||!externalOpen||dissolve.image||'),
    ('libs/JSystem/src/J3DGraphAnimator/J3DNativePlain.h', 'head.samplerMask = head.warpCount = head.alphaLit', 'head.samplerMask = head.alphaLit'),
    ('platforms/3ds/native/game_draw.cpp', '    lent={};refusal=0;failure=Error::none;return std::size_t(at-record);', '    refusal=0;failure=Error::none;return std::size_t(at-record);'),
    ('platforms/3ds/native/game_draw.hpp', 'to=std::max(to,at+bytes);', 'to=at+bytes;'),
    ('platforms/3ds/native/game_draw.cpp', '    nativeAssets.beforeUnload=sync;\n', ''),
    ('platforms/3ds/native/game_draw.cpp', '{flatDrain();nativeRenderer.release(p->texture);}', '{nativeRenderer.release(p->texture);}'),
    ('platforms/3ds/native/game_draw.hpp', '    MaterialHandle material{};std::array<TextureHandle,3> textures{};\n    std::uint16_t vertices{},indices{};\n',
     '    MaterialHandle material{};std::array<TextureHandle,3> textures{};const float* points{};\n    std::uint16_t vertices{},indices{};\n'),
    ('platforms/3ds/native/foliage.cpp', 'struct QueuedBatch {std::uint8_t mesh,material,image,count;};', 'struct QueuedBatch {std::uint8_t mesh,material,image,count;const void* packet;};'),
    ('platforms/3ds/native/lines.hpp', 'struct LineFrame {\n', 'struct LineFrame {\n    const float* points{};\n'),
    ('platforms/3ds/native/game_assets.cpp', '    if(beforeUnload)beforeUnload();\n    if(!asset->model.unload())return false;\n', '    if(!asset->model.unload())return false;\n    if(beforeUnload)beforeUnload();\n'),
    ('platforms/3ds/runtime/native_queue_ctru.cpp', '    drawQueueOverlapHook=overlapSync;\n', ''),
    ('platforms/3ds/runtime/native_queue_ctru.cpp', '    q.sync();\n    drawQueueOverlapHook=nullptr;\n', '    drawQueueOverlapHook=nullptr;\n'),
    ('platforms/3ds/runtime/native_queue_ctru.cpp', '    q.sync(drawqueue::SyncCause::frameEnd,threadRunning?24000:0);\n',
     '    if(threadRunning)q.sync(drawqueue::SyncCause::frameEnd,24000);\n'),
    ('platforms/3ds/runtime/native_queue_ctru.cpp', '    if(threadRunning&&q.beginOverlap(presentation::paired&&presentation::ahead))return;\n    q.sync(drawqueue::SyncCause::frameEnd);\n',
     '    if(threadRunning&&q.beginOverlap(presentation::paired&&presentation::ahead))return;\n'),
    ('platforms/3ds/runtime/native_queue.hpp', 'waitForPictureWorker(finishBudgetMicroseconds);\n            drain(cause);',
     'waitForPictureWorker(finishBudgetMicroseconds);\n            else drain(cause);'),
    ('platforms/3ds/runtime/native_queue.hpp', '    bool busy()const{return owned_.load(std::memory_order_relaxed);}', '    bool busy()const{return overlapping_.load(std::memory_order_relaxed);}'),
    ('platforms/3ds/runtime/game_startup.cpp', '    drawQueuePainterEnd();\n', ''),
    ('platforms/3ds/runtime/game_startup.cpp', '            finishDrawQueuePicture();\n', '            if(ticks>1)finishDrawQueuePicture();\n'),
    ('platforms/3ds/runtime/game_startup.cpp', '            setDrawQueuePainterOpen(true);\n', '            setDrawQueuePainterOpen(true);(void)drawqueue::queue().beginOverlap();\n'),
    ('platforms/3ds/runtime/game_startup.cpp', '            installNativeDrawQueue();\n', '            installNativeDrawQueue();gxArchiveRetirementHook=queueArchiveRetirement;\n'),
    ('platforms/3ds/CMakeLists.txt', '    runtime/native_queue.cpp runtime/native_queue_ctru.cpp ', '    runtime/gx_worker_ctru.cpp runtime/native_queue.cpp runtime/native_queue_ctru.cpp '),
    # The GX worker.
    ('libs/JSystem/src/JKernel/JKRExpHeap.cpp', '    newHeap->field_0x6e = false;\n#if defined(DUSK_TARGET_3DS)\n    if (deferPublication) newHeap->publishChildHeap(parent);\n#endif\n',
     '#if defined(DUSK_TARGET_3DS)\n    if (deferPublication) newHeap->publishChildHeap(parent);\n#endif\n    newHeap->field_0x6e = false;\n'),
    ('platforms/3ds/runtime/gx_heap_overlap.hpp', '    else syncGxOverlap(1);', ''),
    ('platforms/3ds/runtime/gx_worker_ctru.cpp', '    if(!trace){gxOverlapSync(1);return;}', '    if(!trace)return;'),
    ('platforms/3ds/runtime/gx_worker_ctru.cpp', '    gxHeapOverlapHook=reportHeapOverlap;\n', '    gxHeapOverlapHook=+[](const HeapOverlapSite&){};\n'),
    ('platforms/3ds/runtime/gx_worker_ctru.cpp', '    if(!queue.overlapping()||!threadRunning||OSGetCurrentThread()!=gameRecord||', '    if(reason==1||!queue.overlapping()||!threadRunning||OSGetCurrentThread()!=gameRecord||'),
    ('platforms/3ds/runtime/gx_worker_ctru.cpp', '    if(!onOverlappingGameThread()||!features::on(features::More::heapPublish))return false;',
     '    if(!features::on(features::More::heapPublish))return false;'),
    ('libs/JSystem/src/JKernel/JKRArchivePub.cpp', '                if (!dusk::native::retireArchiveBlock(mHeap, JKAR_DATA(fileEntry)))\n',
     '                dusk::native::retireArchiveBlock(mHeap, JKAR_DATA(fileEntry));\n'),
    ('platforms/3ds/runtime/game_startup.cpp', '    retiredArchiveBlocks[retiredArchiveCount++]={heap,block};', '    heap->free(block);retiredArchiveBlocks[retiredArchiveCount++]={heap,block};'),
    ('platforms/3ds/runtime/game_startup.cpp', '            collectGxArchiveRetirements();\n            fpcDt_CollectMarksAfterGpu();\n', ''),
    ('platforms/3ds/runtime/game_startup.cpp', '            previousTicks=ticks;\n', '            previousTicks=ticks;\n            fpcDt_CollectMarksAfterGpu();\n'),
    ('platforms/3ds/runtime/game_startup.cpp', '            gxworker::queue().sync(gxworker::SyncCause::frameEnd,workerFinishBudget);\n',
     '            if(workerFinishBudget)gxworker::queue().sync(gxworker::SyncCause::frameEnd,workerFinishBudget);\n'),
    ('platforms/3ds/runtime/gx_worker.hpp', 'waitForPictureWorker(finishBudgetMicroseconds);\n            drain(cause);',
     'waitForPictureWorker(finishBudgetMicroseconds);\n            else drain(cause);'),
)


def thr4_controls(read_rel):
    """What the negative controls miss (empty: nothing): a mutant no check catches, and a check no mutant
    breaks. Only a check that holds on the real sources counts: one that fails anyway says nothing."""
    real = thr4_checks(read_rel)
    missed, broken = [], set()
    for n, (rel, before, after) in enumerate(THR4_MUTANTS):
        if read_rel(rel).count(before) != 1:
            missed.append(f'#{n} {rel}: anchor not found once')
            continue
        mutated = lambda r, rel=rel, before=before, after=after: read_rel(r).replace(before, after) if r == rel else read_rel(r)
        caught = [what for (held, what), (holds, _) in zip(real, thr4_checks(mutated)) if held and not holds]
        if not caught:
            missed.append(f'#{n} {rel}')
        broken.update(caught)
    return missed + [f'no mutant for: {what}' for held, what in real if held and what not in broken]


def main():
    manager = read('src/f_pc/f_pc_manager.cpp')
    management = body(manager, r'void fpcM_Management\(fpcM_ManagementFunc i_preExecuteFn, fpcM_ManagementFunc i_postExecuteFn\) \{')
    startup = read('platforms/3ds/runtime/game_startup.cpp')

    # ---- I-PACE-7 ----
    check('I-PACE-7', management is not None and ordered(management, [
        'if (nativeTickPaints()) {', 'set_presentation_frames(nativePaintTicks());', 'cAPIGph_Painter();',
        'set_presentation_frames(1.0f);', '} else if (JUTFader* fader = mDoGph_gInf_c::getFader()) {', 'fader->advance();']),
        'fpcM_Management paints only on the painting tick, with the paint frames; the other ticks advance the fader')
    check('I-PACE-7', management is not None and ordered(management, [
        'const bool drawTick = nativeTickDraws();', 'if (drawTick &&', 'set_presentation_frames(nativeDrawTicks());',
        'fpcDw_Handler(', 'set_presentation_frames(1.0f);']),
        'fpcM_Management enters the lists only on the drawing tick, with the draw frames')
    check('I-PACE-7', ordered(startup, [
        'const bool lockPicture=', 'if(resetTiming){', 'if(!lockPicture&&picturePace.anchored){', 'const unsigned ticks=lockPicture?',
        'duskNativePaintTicks=float(previousTicks);', 'for(unsigned tick=0;tick<ticks;++tick){', 'duskNativeTickPaint=tick==0;',
        'fapGm_Execute();', 'duskNativeTickPaint=duskNativeTickDraw=true;', 'previousTicks=ticks;']),
        'the picture loop: lock, reset, tick choice, frames, per-tick roles, previousTicks, in this order')

    # ---- I-PACE-8 ----
    check('I-PACE-8', management is not None and ordered(management, [
        'fpcDt_Handler();', 'fpcCt_Handler()', 'fpcEx_Handler(', 'fpcDw_Handler(', 'if (!drawTick && nativeTickLogic()) {',
        'fpcM_DrawIterater(dScnPly_LogicOnlyDraw);']),
        'deletion, creation, execute, then the draw or (ticks that do not draw) the scene logic alone')
    play = read('src/d/d_s_play.cpp')
    draw = body(play, r'static int dScnPly_Draw\(dScnPly_c\* i_this\) \{')
    logic_only = body(play, r'int dScnPly_LogicOnlyDraw\(void\* i_proc, void\*\) \{')
    before = body(play, r'static void dScnPly_DrawLogicBefore\(dScnPly_c\* i_this\) \{')
    for name, b in (('dScnPly_Draw', draw), ('dScnPly_LogicOnlyDraw', logic_only)):
        check('I-PACE-8', b is not None and b.count('dScnPly_DrawLogicBefore(') == 1 and b.count('dScnPly_DrawLogicAfter(') == 1
              and b.index('dScnPly_DrawLogicBefore(') < b.index('dScnPly_DrawLogicAfter('),
              f'{name} runs the draw-phase logic once (before, then after)')
    check('I-PACE-8', before is not None and 'dComIfG_Ccsp()->Move();' in before, 'the collision pass is in that logic')
    check('I-PACE-8', logic_only is not None and 'fpcPause_IsEnable(proc, 2)' in logic_only,
          'the logic-only pass keeps the draw pause test of fpcDw_Execute')
    actor = read('src/f_op/f_op_actor.cpp')
    delete = body(actor, r'static int fopAc_Delete\(void\* i_this\) \{')
    check('I-PACE-8', delete is not None and ordered(delete, ['nativeRemoveColliders(actor);', 'fpcMtd_Delete(']),
          "fopAc_Delete removes the actor's colliders before its delete method")

    # ---- I-PACE-9 ----
    check('I-PACE-9', management is not None and re.search(
        r'if \(!fapGm_HIO_c::isCaptureScreen\(\) && nativeTickPaints\(\)\) \{\s*dComIfGd_peekZdata\(\);', management) is not None,
        'the 3DS peek runs only on the painting tick')
    judged_peeks = {
        ('src/f_pc/f_pc_manager.cpp', 'dComIfGd_peekZdata'): 2,  # the 3DS branch (checked above) and the desktop #else
        ('src/d/d_com_inf_game.cpp', 'peekZdata'): 1,             # body of dComIfGd_peekZdata
        ('include/d/d_com_inf_game.h', 'peekZdata'): 1,           # inline body of dComIfGd_peekZdata
        ('include/d/d_drawlist.h', 'peekData'): 1,                # dDlst_list_c::peekZdata -> mPeekZ.peekData()
        ('src/d/d_drawlist.cpp', 'GXPeekZ'): 1,                   # inside dDlst_peekZ_c::peekData
    }
    seen = {}
    pattern = re.compile(r'(?<![\w:])(?:[\w.>-]*?\.|->)?(dComIfGd_peekZdata|peekZdata|peekData|GXPeekZ)\s*\(([^)]*)\)\s*;')
    for base in ('src', 'include', 'libs/JSystem'):
        for path in (SRC / base).rglob('*'):
            if path.suffix not in ('.cpp', '.h', '.hpp', '.c', '.inc'):
                continue
            text = strip_comments(path.read_text(errors='replace'))
            for m in pattern.finditer(text):
                line_start = text.rfind('\n', 0, m.start()) + 1
                prefix = text[line_start:m.start()]
                if re.search(r'\b(?:void|inline|DUSK_NOINLINE)\s+(?:[\w:]+::)?$', prefix):
                    continue  # a declaration
                key = (str(path.relative_to(SRC)), m.group(1))
                seen[key] = seen.get(key, 0) + 1
    unexpected = {k: v for k, v in seen.items() if judged_peeks.get(k) != v}
    missing = {k: v for k, v in judged_peeks.items() if seen.get(k) != v}
    check('I-PACE-9', not unexpected and not missing,
          'depth peek call sites are exactly the judged ones' + (f' (new or changed: {unexpected}, gone: {missing})' if unexpected or missing else ''))

    # ---- I-PACE-10 ----
    transition = read('platforms/3ds/runtime/scene_transition.cpp')
    check('I-PACE-10', 'if(warmup.pictures==1)return TransitionEvent::warmingStarted;' in transition
          and 'if(!warmup.ready()&&!warmup.expired(elapsed))return TransitionEvent::none;' in transition,
          'sceneTransitionPictureEnd: first warm picture starts, later ones end on ready() or expired()')
    check('I-PACE-10', re.search(r'if \(fader && fader->getStatus\(\) == JUTFader::None\) \{\s*state = State::warming;', transition) is not None,
          'warming only behind an opaque fader')
    check('I-PACE-10', 'return dusk::native::transitionWarming() && fader == mDoGph_gInf_c::getFader();' in transition,
          'the curtain holds only the screen fader, only while warming')
    fader = read('libs/JSystem/src/JUtility/JUTFader.cpp')
    advance = body(fader, r'void JUTFader::advance\(\) \{')
    check('I-PACE-10', advance is not None and re.search(r'^\{\s*#if defined\(DUSK_TARGET_3DS\)\s*if \(duskNativeCurtainHeld\(this\)\) \{\s*mColor\.a = 0xFF;\s*return;', advance) is not None,
          'JUTFader::advance stays opaque and frozen while the curtain holds')
    check('I-PACE-10', re.search(r'case TransitionEvent::released:[^;]*;[^}]*?resetTiming=true;break;', startup) is not None,
          'the release asks for the timing reset (game clock, logic pace, picture pace)')
    check('I-PACE-10', re.search(r'const bool lockPicture=[^;]*!transitionHeld\(\)&&!transitionWarming\(\);', startup) is not None
          and re.search(r'const unsigned ticks=lockPicture\?[^;]*transitionWarming\(\)\?1:', startup) is not None,
          'no picture lock while held; one tick while warming')

    # ---- I-LOAD-12 ----
    may_open = body(transition, r'extern "C" bool duskNativeTransitionMayOpen\(\) \{')
    check('I-LOAD-12', may_open is not None and ordered(may_open, [
        'hold.begin(t);', 'const auto release = hold.observe(t, creates, dvd, player, modelsRead());',
        'if (release == CurtainLoadHold::Release::hold) return false;']),
        'duskNativeTransitionMayOpen decides with CurtainLoadHold (scene_transition.hpp)')
    overlap = read('src/f_op/f_op_overlap_req.cpp')
    check('I-LOAD-12', 'if (i_overlapReq->base.flag2 == 2 && !i_overlapReq->peektime && duskNativeTransitionMayOpen()) {' in overlap,
          "the hold is asked only by the overlap's fade-out wait")

    # ---- I-THR-4 ----
    for ok, what in thr4_checks(read):
        check('I-THR-4', ok, what)
    missed = thr4_controls(read)
    check('I-THR-4', not missed, f'every I-THR-4 negative control ({len(THR4_MUTANTS)} mutants) fails a check that holds, and every check has one' +
          (f' (missed: {missed})' if missed else ''))

    # ---- I-THR-14 and I-THR-19 ----
    runtime_files = [p for p in (SRC / 'platforms/3ds').rglob('*') if p.suffix in ('.cpp', '.hpp', '.h', '.c')
                     and 'tests' not in p.parts]
    runtime_files += [p for base in ('src', 'libs/JSystem/src', 'include') for p in (SRC / base).rglob('*') if p.suffix in ('.cpp', '.h', '.hpp')]
    bad_success = []
    flag_joins = []
    handles = []
    for path in runtime_files:
        text = strip_comments(path.read_text(errors='replace'))
        rel = str(path.relative_to(SRC))
        for m in re.finditer(r'R_(?:SUCCEEDED|FAILED)\s*\(\s*(threadJoin|svcWaitSynchronization\w*|OSJoinThread|platformJoinThread)\s*\(', text):
            bad_success.append(f'{rel}: {m.group(1)}')
        for m in re.finditer(r'(\w+)\s*=\s*(svcWaitSynchronization\w*|threadJoin)\s*\(', text):
            var = m.group(1)
            if re.search(r'R_(?:SUCCEEDED|FAILED)\s*\(\s*' + re.escape(var) + r'\s*\)', text[m.end():m.end() + 400]):
                bad_success.append(f'{rel}: {var} from {m.group(2)}')
        if re.search(r'\bthreadJoin\s*\(', text):
            flag_joins.append(rel)
        if re.search(r'svcWaitSynchronization\w*\s*\(\s*threadGetHandle\s*\(', text):
            flag_joins.append(rel + ' (handle taken at the wait)')
        for m in re.finditer(r'\bthreadGetHandle\s*\(', text):
            handles.append(rel)
    check('I-THR-14', not bad_success, 'no join or wait result judged with R_SUCCEEDED/R_FAILED' + (f': {bad_success}' if bad_success else ''))
    check('I-THR-14', not flag_joins, "no join through libctru's finished flag (threadJoin) or a handle taken after the thread may have ended"
          + (f': {flag_joins}' if flag_joins else ''))
    judged_handles = {
        'platforms/3ds/main.cpp': 1,                      # stopNativeSdWriter (ordered below)
        'platforms/3ds/runtime/pad_native.cpp': 1,        # stopBenchmarkInputSampler (ordered below)
        'platforms/3ds/runtime/thread_backend_ctru.cpp': 1,  # platformCreateThread, under OSCreateThread's lock before the start checkpoint
        'platforms/3ds/runtime/core_probe_ctru.cpp': 1,   # busyWindow (ordered below)
        'platforms/3ds/runtime/freeze_guard_ctru.cpp': 2, # freezeGuardStop (ordered below)
        'platforms/3ds/runtime/audio_ndsp.cpp': 1,        # checkCore (ordered below)
        'platforms/3ds/runtime/core_idle_ctru.cpp': 1,    # coreidle::stop, the idle counters (ordered below)
    }
    counted = {h: handles.count(h) for h in set(handles)}
    check('I-THR-19', counted == judged_handles, 'kernel handle sites are exactly the judged ones' +
          ('' if counted == judged_handles else f' (found {counted})'))
    main_cpp = read('platforms/3ds/main.cpp')
    pad = read('platforms/3ds/runtime/pad_native.cpp')
    guard = read('platforms/3ds/runtime/freeze_guard_ctru.cpp')
    probe = read('platforms/3ds/runtime/core_probe_ctru.cpp')
    audio = read('platforms/3ds/runtime/audio_ndsp.cpp')
    idle = read('platforms/3ds/runtime/core_idle_ctru.cpp')
    for row, name, text, sig, order in (
            ('I-THR-19', 'stopNativeSdWriter', main_cpp, r'void stopNativeSdWriter\(\)\{',
             ['threadGetHandle(sdWriter);', 'sdWriterStop.store(true', 'svcWaitSynchronization(kernel,U64_MAX);', 'threadFree(sdWriter);']),
            ('I-THR-19', 'stopBenchmarkInputSampler', pad, r'std::int32_t stopBenchmarkInputSampler\(\)\{',
             ['threadGetHandle(sampler);', 'samplerStopping=true;', 'svcWaitSynchronization(kernel,', 'if(joined!=0)return joined;', 'threadFree(sampler);']),
            ('I-THR-19', 'freezeGuardStop', guard, r'void freezeGuardStop\(\)\{',
             ['threadGetHandle(guard);', 'threadGetHandle(helper->thread)', 'LightEvent_Signal(&stopEvent);',
              'if(svcWaitSynchronization(guardKernel,U64_MAX)==0)threadFree(guard);', 'helpersStop=true;',
              'if(svcWaitSynchronization(kernel,U64_MAX)==0)threadFree(helper->thread);']),
            ('I-THR-14', 'busyWindow', probe, r'bool busyWindow\(int core,void\* memory,std::uint32_t& loops,Gsp& gsp,std::uint32_t& fpscr\)\{',
             ['threadGetHandle(thread);', 'task.stop.store(true', 'if(svcWaitSynchronization(kernel,2000000000ll)==0)threadFree(thread);']),
            ('I-THR-19', 'checkCore', audio, r'CoreCheck checkCore\(int core\)\{',
             ['checkRelease.load(std::memory_order_acquire)', 'threadGetHandle(thread);', 'checkRelease.store(true',
              'if(svcWaitSynchronization(kernel,100000000)==0)threadFree(thread);']),
            ('I-THR-19', 'coreidle::stop', idle, r'void stop\(\)\{',
             ['threadGetHandle(slot.thread);', 'slot.stopping.store(true', 'if(svcWaitSynchronization(kernel,2000000000ll)==0)threadFree(slot.thread);'])):
        b = body(text, sig)
        check(row, b is not None and ordered(strip_comments(b), order), f'{name}: handle before the stop signal, result 0 only before threadFree')

    # ---- I-THR-16 ----
    place = body(audio, r'Placement choosePlacement\(\)\{')
    ok = place is not None and 'struct Placement {int core{2};' in audio
    if place is not None:
        for m in re.finditer(r'placement\.core=(\d);', place):
            preceding = place[:m.start()].rstrip().splitlines()[-1]
            ok = ok and 'if(check.ran){' in preceding
    check('I-THR-16', ok, 'the mixer leaves core 2 only where checkCore saw its thread run beside the caller')

    # ---- I-THR-17 ----
    dvd = read('src/m_Do/m_Do_dvd_thread.cpp')
    check('I-THR-17', re.search(r'#if defined\(DUSK_TARGET_3DS\)\n(?://[^\n]*\n)*#define DUSK_DVD_COMPLETE\(\) __atomic_store_n\(&mIsDone, true, __ATOMIC_RELEASE\)\n', dvd) is not None,
          'completion is an atomic release store')
    check('I-THR-17', '#define DUSK_DVD_COMPLETE_RETURN(value) do { const s32 duskResult = (value); DUSK_DVD_COMPLETE(); return duskResult; } while (0)' in dvd,
          'the result is taken before completion is published')
    executes = re.findall(r's32 (mDoDvdThd_\w+)::execute\(\) \{', dvd)
    ok = len(executes) >= 6
    for name in executes:
        b = strip_comments(body(dvd, r's32 ' + name + r'::execute\(\) \{') or '')
        ok = ok and b.count('DUSK_DVD_COMPLETE_RETURN(') == 1 and 'return' not in b.replace('DUSK_DVD_COMPLETE_RETURN', '') \
            and 'mIsDone' not in b and re.search(r'DUSK_DVD_COMPLETE_RETURN\([^;]*\);\s*\}$', b) is not None
    check('I-THR-17', ok, f'every execute() ({len(executes)}) ends with one DUSK_DVD_COMPLETE_RETURN and touches nothing after it')
    plain = [m.start() for m in re.finditer(r'->mIsDone = true;', dvd)]
    ok = True
    for at in plain:
        fn = dvd.rfind('::create(', 0, at)
        ok = ok and fn > dvd.rfind('::execute()', 0, at)
    check('I-THR-17', ok, 'the other writes of mIsDone are in create() on the game thread (a command never queued)')
    header = read('include/m_Do/m_Do_dvd_thread.h')
    check('I-THR-17', 'inline s32 sync() { const s32 done = __atomic_load_n(&mIsDone, __ATOMIC_ACQUIRE); return done; }' in header,
          'sync() is an acquire load')

    # ---- I-THR-20 ----
    # The protocol is runtime/session_record.hpp: the first final record claims
    # the session and publishes its text before a bounded wait; the writer writes the
    # final record again after a running write that the session became final during.
    records = strip_comments(read('platforms/3ds/runtime/session_record.hpp'))

    def method(text, signature):
        at = text.find(signature)
        end = text.find('\n    }\n', at)
        return None if at < 0 or end < 0 else text[at:end + 7]
    finish = method(records, 'bool finish(const char* record) {')
    check('I-THR-20', 'constexpr unsigned finalWaitTries = 300;' in records and finish is not None and
          ordered(finish, ['if (final_.exchange(true, std::memory_order_acq_rel)) {', 'return false;',
                           'ready_.store(true, std::memory_order_release);',
                           'k < finalWaitTries && !(locked = io_.tryLock())', 'io_.sleepMs();', 'io_.write(text_);',
                           'if (locked) {', 'io_.unlock();', 'return true;']),
          'a final record claims the session first (a later one is dropped), publishes its text, '
          'waits up to 300 x 1 ms for the lock, then writes')
    running = method(records, 'void writeRunning(char* pending) {')
    check('I-THR-20', running is not None and
          ordered(running, ['io_.lock();', 'if (pending[0] != 0 && !isFinal()) {', 'io_.write(pending);',
                            'if (ready_.load(std::memory_order_acquire)) {', 'io_.write(text_);', 'pending[0] = 0;',
                            'io_.unlock();']) and running.count('io_.write(') == 2,
          'the writer checks the final flag under the lock and writes a final record published during its write again')
    check('I-THR-20', records.count('final_.store(') == 0 and records.count('final_.exchange(') == 1,
          'the final flag is set only by the claim of finish()')
    canary = read('platforms/3ds/runtime/gpu_canary_ctru.cpp')
    stripped = strip_comments(canary)
    check('I-THR-20', 'bool finalSessionWrite(const char* record){return sessionRecords.finish(record);}' in stripped and
          'dusk::native::session_record::Records<SessionIo> sessionRecords;' in stripped and
          'bool tryLock()const{return LightLock_TryLock(&sessionLock)==0;}' in stripped and
          'void lock()const{LightLock_Lock(&sessionLock);}' in stripped and
          'void unlock()const{LightLock_Unlock(&sessionLock);}' in stripped and
          'void sleepMs()const{svcSleepThread(1000000);}' in stripped and
          'void write(const char* text)const{writeSession(text);}' in stripped,
          'the GPU guard runs session_record.hpp with the session lock, 1 ms sleeps and the session slot')
    writer = body(canary, r'void gpuCanaryWriteSessionRecord\(\)\{')
    check('I-THR-20', writer is not None and 'sessionRecords.writeRunning(sessionPending);' in writer,
          'the SD writer writes the running record through Records::writeRunning')
    calls = [m.start() for m in re.finditer(r'(?<!bool )\bfinalSessionWrite\(', stripped)]
    check('I-THR-20', len(calls) >= 3 and 'sessionFinal' not in stripped and 'sessionRecords.finish(' in stripped
          and stripped.count('sessionRecords.finish(') == 1,
          f'every final record ({len(calls)}) goes through finalSessionWrite (no other final flag)')
    slot_writes = re.findall(r'durableSlotWrite\(sessionSlot,([^)]*)\)', stripped)
    tagged = body(canary, r'bool writeSession\(const char\* text\)\{')
    check('I-THR-20', tagged is not None and slot_writes == ['tagged'] and
          ordered(tagged, ['"%.220sbuild=%s\\n",text,releaseName()', 'std::size_t(n)<sizeof(tagged)',
                           'durableSlotWrite(sessionSlot,tagged)']),
          'the session and its release tag are written to the same slot in one bounded write')
    writes = re.findall(r'(?<!bool )\bwriteSession\s*\(([^)]*)\)', stripped)
    check('I-THR-20', sorted(writes) == sorted(['text', '"running frame=0 stage=boot\\n"']),
          f'only SessionIo::write and the boot record request a session write (found {writes})')

    for line in passed:
        print('ok', line)
    for line in failures:
        print('FAIL', line)
    print(f'pace-threads source gate: {len(passed)} checks passed, {len(failures)} failed')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
