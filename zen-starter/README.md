# Zen starter

From the `zen-v3` root, use the self-hosted compiler on Apple silicon.

```sh
package=$(./build/mac-arm64/zen-native build zen-starter/Package.z -o build)
"$package/targets/triage/triage"
```

The Linux VM can use the bootstrap compiler.

```sh
package=$(./dev/vm shell ./build/zen build zen-starter/Package.z -o build)
./dev/vm shell "$package/targets/triage/triage"
```

The program prints `Queue for support`. The [manifest](Package.z) declares
`starter` as a dependency. The [caller](src/cli.z) selects its exports with
`{ticket, triage_ticket} = @pkg.local.starter`. The build also writes `libstarter.a`
and its checked public interface `starter.zh` under `targets/starter/`.
The CLI exports `main*` directly from `src/cli.z` and uses `println` from
`@pkg.std.stdout`. The package driver links its native provider automatically.

## Run the same package in Node

From the repository root with a [Mac build](../dev/README.md#run-zen-directly-on-an-apple-silicon-mac), emit the library, CLI and standard output modules into a new directory. The web provider calls `console.log`.

```sh
out=$(mktemp -d)
cp zen-starter/src/main.zh "$out/starter.zh"
./build/mac-arm64/zen --batch --target-os=web --emit=js --interfaces "$out" -- \
    zen-starter/src/main.z "$out/starter.mjs" zen-starter/src/cli.z "$out/cli.mjs" \
    std/stdout.z "$out/stdout.mjs" std/stdout_web.z "$out/stdout_web.mjs"
node --input-type=module - "$out" <<'JS'
const dir = process.argv[2]
const starter = await import(dir + "/starter.mjs")
const cli = await import(dir + "/cli.mjs")
const web = await import(dir + "/stdout_web.mjs")
const stdout = await import(dir + "/stdout.mjs")
const output = stdout.instantiate(web.instantiate({ console }))
process.exitCode = Number(cli.instantiate({ ...starter, ...output }).main())
JS
```
