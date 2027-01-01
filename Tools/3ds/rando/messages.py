"""Keep the seed's original message callbacks, operation names and actor flow fixups."""


def _sections(path):
    code = path.read_text()

    def section(start, end):
        begin = code.index(start)
        return code[begin:code.index(end, begin)]

    return section


def generate(src, out, sdk):
    out = out / 'src'
    include = sdk / 'sdk/include/mods'
    services = sdk / 'src/dusk/mods/svc'
    flow = _sections(include / 'svc/flow.h')
    message = _sections(include / 'svc/message.h')
    api = _sections(include / 'api.h')
    data = _sections(include / 'svc/flow.hpp')
    internal = _sections(services / 'flow.hpp')
    runtime = _sections(services / 'flow.cpp')
    items = _sections(services.parent / 'item_checks.cpp')
    section = _sections(src / 'src/messages.cpp')

    # Only the SDK wire formats and constructors are portable; the mod loader
    # metadata in api.h describes 64-bit host pointers.
    (out / 'rando_flow_types.h').write_text(
        '#pragma once\n#include <cstdint>\n'
        + api('typedef struct ModContext ModContext;', 'typedef struct ModError')
        + flow('typedef uint16_t FlowQueryId;', 'typedef struct FlowService')
        + message('typedef uint16_t MessageId;', 'typedef struct MessageVariantData')
        + 'namespace dusk::flow {\n'
        + internal('inline constexpr uint16_t kCustomNodeMin', '/* Associates')
        + '}\n'
    )
    # Preserve the SDK's checks for invalid targets, empty queries and absent
    # language variants before a node reaches dMsgFlow's execution loop.
    validation = runtime('bool target_in_resource(', 'bool valid_encoded_text(')
    validation = validation.replace(
        'graph_for_node(resource.group, target, true) != nullptr',
        'resource.group < graphs.size() && graphs[resource.group].nodes.contains(target)')
    validation = validation.replace(
        'graph_for_edge(resource.group, edge, true) != nullptr',
        'resource.group < graphs.size() && edge - kCustomEdgeMin < graphs[resource.group].edges.size()')
    validation = (validation[:validation.index('const auto customMessage =')]
                  + 'const bool messageValid = messageIndex < kCustomMessageMin ?\n'
                  + '            messageIndex < resource.entryCount : hasVariant(resource.group, messageIndex);\n'
                  + validation[validation.index('        return messageValid'):])
    (out / 'message_resources.inc').write_text(
        internal('namespace detail {', '}  // namespace dusk::flow')
        + runtime('struct ResourceInfo {', 'struct PatchRecord {')
        + runtime('bool parse_resource(', 'const GraphRecord* graph_for_node(')
        + validation
        + runtime('bool valid_encoded_text(', 'size_t encoded_text_size(')
    )
    (out / 'message_codes.inc').write_text(
        runtime('static const JMessage::TResource* processor_resource_for_group(',
                'bool custom_message_for_processor(')
    )
    (out / 'message_builders.inc').write_text(
        'namespace mods::flow {\nusing dusk::write_bits;\n'
        + data('constexpr FlowNodeData message(', 'class Graph {')
        + data('class MessageStyle {', 'class MessageVariant {')
        + '}\n'
    )
    # Fishing and dungeon actors own delivery on 3DS. Shad has no separate
    # grant, so retain his original silent queue entry at display time.
    (out / 'reward_messages.inc').write_text(
        'namespace dusk::mods {\nnamespace {\n'
        + items('struct MessageCheck {', 'std::unordered_map<LoadedMod*')
        .replace('bool enqueueAtDisplay = true;', 'bool enqueueAtDisplay = false;')
        .replace('.vanillaItem = dItemNo_COPY_ROD_2_e,',
                 '.vanillaItem = dItemNo_COPY_ROD_2_e, .enqueueAtDisplay = true,')
        + items('const char* current_stage_name()', 'std::string chest_check_name(')
        + items('bool ilia_memory_context()', 'void invalidate_committed_check(')
        + '}\n'
        + items('uint32_t item_check_message(', 'uint32_t item_give_tag_chest(')
        + '}\n'
    )

    # A single fixed seed owns every graph. Resolve callback IDs statically in
    # registration order, without the desktop mod loader or per-mod handles.
    operations = section('bool resolve_query(', 'ModResult add_custom_node(')
    tables = ''
    for kind, callbacks in (
        ('Query', [('eventFlag', 'event_flag'), ('changeTime', 'change_time'),
                   ('returnToSpawn', 'return_to_spawn')]),
        ('Event', [('changeTime', 'change_time'), ('returnToSpawn', 'return_to_spawn'),
                   ('removeTradeItem', 'remove_trade_item')]),
    ):
        functions = []
        for index, (handle, suffix) in enumerate(callbacks):
            token = f's_{handle}{kind}.id()'
            if operations.count(token) != 1:
                raise ValueError(f'Unexpected flow callback: {token}')
            operations = operations.replace(token, f'dusk::flow::kCustom{kind}Min + {index}')
            functions.append(f'{kind.lower()}_{suffix}')
        tables += f'constexpr Flow{kind}Fn {kind.lower()}Handlers[] = {{{", ".join(functions)}}};\n'

    # The original patch writer resolves every node kind, including references
    # to custom messages and forward edges. Use it for virtual nodes too.
    patch = section('ModResult apply_flow_patch(', 'ModResult resolve_actor_flow(')
    patch = (patch[:patch.index('mods::flow::GraphBuilder& builder')]
             + 'Graph& builder, u16 index) {\n    '
             + patch[patch.index('if (flow.type'):].replace('flow.patchIndex.value()', 'index'))
    (out / 'messages.inc').write_text(
        section('constexpr uint16_t kMessageGroupCount', 'mods::flow::Query s_eventFlagQuery')
        + section('uint32_t read_parameter(', 'std::vector<uint8_t> encoded_text(')
        + tables
        + section('mods::flow::MessageStyle message_style(', 'ModResult register_custom_messages(')
        + operations + patch
        + section('ModResult resolve_actor_flow(', 'ModResult register_graphs(')
    )
