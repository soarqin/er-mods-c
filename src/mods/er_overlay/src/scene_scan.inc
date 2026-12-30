static const char *scan_scene(Addresses *out){
    uint32_t submit = unique(QUEUE_SUBMIT);
    if (!submit)
        return ("draw queue submit signature is missing or ambiguous");
    uint32_t enqueue = relative(submit + 0x3a, 1, 5);
    if (enqueue != relative(submit + 0x57, 1, 5) || !matches(enqueue, QUEUE_CALLBACK))
        return ("draw queue callback contract changed");
    uint32_t sort = relative(submit + 0x5f, 1, 5);
    uint32_t execute = relative(submit + 0x84, 1, 5);
    if (!matches(sort, QUEUE_SORT) || !matches(execute, QUEUE_EXECUTE))
        return ("draw queue sort/execute contract changed");
    uint32_t consume = relative(execute + 0xd, 1, 5);
    if (!matches(consume, QUEUE_CONSUME))
        return ("draw queue flush-before-callback contract changed");
    uint32_t begin = relative(submit + 0x30, 3, 7);
    if (!matches(begin, BEGIN_CALLBACK))
        return ("draw scene begin callback changed");
    uint32_t setup = relative(begin + 0x4a, 1, 5);
    if (!matches(setup, SCENE_SETUP))
        return ("draw scene layout changed");
    uint32_t factory = unique(RTV_CREATE);
    if (!factory)
        return ("render target view format contract changed");
    Addresses found={0};
    found.composite = unique(UI_COMPOSITE);
    uint32_t postAgain = 0, compositeSwap = 0;
    if (!found.composite || !PE_READ(found.composite + 0x114, found.renderPostOffset) || !PE_READ(found.composite + 0x248, postAgain) ||
        !PE_READ(found.composite + 0x46, compositeSwap) || found.renderPostOffset != postAgain || !found.renderPostOffset || found.renderPostOffset > 4096)
        return ("native UI composition/scene target contract changed");
    uint32_t nativeEnqueue = unique(NATIVE_ENQUEUE), indexAgain = 0;
    if (!nativeEnqueue || relative(found.composite + 0x4b0, 1, 5) != nativeEnqueue || !PE_READ(nativeEnqueue + 0x23, found.queueIndexOffset) ||
        !PE_READ(nativeEnqueue + 0x4e, indexAgain) || !PE_READ(nativeEnqueue + 0x5e, found.queuesOffset) || found.queueIndexOffset != indexAgain || !found.queueIndexOffset ||
        found.queueIndexOffset > 4096 || !found.queuesOffset || found.queuesOffset > 4096)
        return ("native UI composition queue layout changed");
    found.submit = submit;
    found.enqueue = enqueue;
    found.consume = consume;
    found.pixelFormat = relative(factory + 0x64, 1, 5);
    found.renderViewVtable = vtable(".?AVCGRenderTargetView@DLCG3@@");
    found.textureVtable = vtable(".?AVCGTexture2D@DLCG3@@");
    if (!found.pixelFormat || !found.renderViewVtable || !found.textureVtable)
        return ("render target RTTI/format converter is missing");
    if (!PE_READ(setup + 0x4c, found.swapChainsOffset) || !PE_READ(setup + 0xfe, found.viewportOffset) || !PE_READ(consume + 0x25, found.contextEnvironmentOffset))
        return ("draw scene operands are truncated");
    if (compositeSwap != found.swapChainsOffset)
        return ("native UI compositor uses a different swap-chain layout");
    // The consumer's batched flush forwards through two small engine thunks.
    uint32_t flush = relative(consume + 0xb2, 1, 5);
    const char * forward = "48 8B 49 ?? E9 ?? ?? ?? ??";
    if (!matches(flush, forward))
        return ("draw queue backend forwarding changed");
    uint8_t backend = 0;
    if (!PE_READ(flush + 3, backend))
        return ("draw queue backend operand is truncated");
    uint32_t batch = relative(flush + 4, 1, 5);
    for (int i = 0; i < 4; ++i) {
        uint8_t opcode = 0;
        if (!PE_READ(batch, opcode) || opcode != 0xe9)
            break;
        batch = relative(batch, 1, 5);
    }
    const char * queueLoad = "48 8B 41 ?? 48 89 45 C0 41 8B D8";
    const char * submitLists = "48 8B 07 4D 8B C7 8B D3 48 8B CF FF 50 50";
    uint8_t queue = 0;
    if (!matches(batch + 0x3d, queueLoad) || !matches(batch + 0x229, submitLists) || !PE_READ(batch + 0x40, queue))
        return ("native ExecuteCommandLists contract changed");
    found.backendOffset = backend;
    found.queueOffset = queue;
    if (!found.swapChainsOffset || found.swapChainsOffset > 4096 || !found.viewportOffset || found.viewportOffset > 4096 || found.contextEnvironmentOffset > 16384 || !backend ||
        !queue)
        return ("draw scene offsets are out of range");
    *out = found;
    return NULL;
}
