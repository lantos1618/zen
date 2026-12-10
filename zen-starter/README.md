# Zen starter

`build.z` shows a Zig-style build recipe in Zen syntax: choose the target
and optimization mode, declare the static library, and register it for
installation. The recipe imports its package metadata from `packages.z`
and uses the package name for the library. The package has no dependencies. Both files illustrate planned tooling; the bootstrap does not load
them yet.

Build and run the starter with the current bootstrap from the `zen-v3` root.

```sh
package=$(./dev/vm shell ./build/zen build zen-starter/Package.z -o build)
./dev/vm shell "$package/targets/triage/triage"
```

The program prints `Queue for support`. The build also writes `libstarter.a`
and its checked public interface `starter.zh` under `targets/starter/`.
`src/cli.zh` declares the executable's Zen entry point and `src/cli.z` implements it.
