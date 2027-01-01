# Project documentation

Write all project documentation in English. This applies to new and existing documents, including this file, READMEs, API guides, public API comments, research notes, and the prose and comments in examples.

## Keeping the er_param and er_overlay APIs in sync

When changing either public API, **update the implementation, public header comments, and module guide in the same change**. This also applies to implementation changes that affect behavior visible to callers. If both modules change, update both guides.

| Module | Declarations and related types | Exported table | Standalone guide |
| --- | --- | --- | --- |
| er_param | [er_param_api.h](src/mods/er_param/include/er_param/er_param_api.h), [param.h](src/mods/er_param/include/er_param/param.h), and related public types | [provider.c](src/mods/er_param/src/provider.c) | [er_param/API.md](src/mods/er_param/API.md) |
| er_overlay | [er_overlay_api.h](src/mods/er_overlay/include/er_overlay/er_overlay_api.h) and [keys.h](src/mods/er_overlay/include/er_overlay/keys.h) | [provider.c](src/mods/er_overlay/src/provider.c) | [er_overlay/API.md](src/mods/er_overlay/API.md) |

### Requirements

1. Check export names, function tables, struct layouts, enums, and macros against the implementation. For compatible extensions, append members to the end of the table and preserve the order, types, and semantics of existing members. When adding members, update the provider's `api_version`, the member bindings, and the minimum version in the guide. Also check `size` for `er_overlay`. For breaking changes, prevent older clients from calling the new table with the old layout. Explain how to handle those clients and include a migration example.
2. Document each public declaration alongside the code. Cover purpose, parameter units and nullability, return values, failure conditions, thread restrictions, callback timing, ownership, and lifetime as applicable. When removing, renaming, or deprecating an interface, clean up outdated comments and examples.
3. Keep each `API.md` self-contained. Update build dependencies, DLL load order, API lookup and version checks, usage and cleanup examples, and error handling. Update any READMEs and in-tree callers that rely on the changed behavior.

### Pre-commit checks

- Check each exported member against its declaration, comments, and guide. Document every new member and remove examples that recommend deleted interfaces.
- Compile the affected examples on Windows x64. The PowerShell snippet below combines each guide's C blocks in document order and uses Clang to check declarations and calls.
- Build the affected providers and clients and run the existing tests. Report the results and any runtime scenarios left untested. An API change is incomplete until its comments and documentation are up to date.

```powershell
foreach ($name in 'er_param', 'er_overlay') {
    $dir = "src/mods/$name"
    $guide = Get-Content -Raw -Encoding UTF8 "$dir/API.md"
    $samples = [regex]::Matches($guide, '(?ms)^```c\r?\n(.*?)^```')
    if (!$samples.Count) { throw "No C examples in $dir/API.md" }
    $code = ($samples | ForEach-Object { $_.Groups[1].Value }) -join "`n"
    $code | clang -std=c11 -D_CRT_SECURE_NO_WARNINGS -Wall -Wextra -Werror -I "$dir/include" -fsyntax-only -x c -
    if ($LASTEXITCODE) { throw "Check failed for $dir/API.md" }
}
```

If the `build` directory already exists with `BUILD_TESTING` enabled, run the following commands from the repository root.

```powershell
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```
