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
`src/cli.zh` declares the executable's Zen entry point and `src/cli.z` implements it.

## Run the same package in Node

From the repository root with a [Mac build](../dev/README.md#run-zen-directly-on-an-apple-silicon-mac), emit the library and CLI into a new directory. The CLI imports the library's functions and gets a host function for writing bytes.

```sh
out=$(mktemp -d)
cp zen-starter/src/main.zh "$out/starter.zh"
./build/mac-arm64/zen --batch --emit=js --interfaces "$out" -- \
    zen-starter/src/main.z "$out/starter.mjs" zen-starter/src/cli.z "$out/cli.mjs"
node --input-type=module - "$out" <<'JS'
import { writeSync } from "node:fs"
const dir = process.argv[2]
const starter = await import(dir + "/starter.mjs")
const cli = await import(dir + "/cli.mjs")
const host = { zen_host_write_slice(fd, bytes) { return writeSync(Number(fd), bytes) === bytes.length } }
process.exitCode = Number(cli.instantiate(host, starter).main())
JS
```
