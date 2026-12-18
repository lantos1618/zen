# Text statistics

Run from the repository root on Apple silicon.

```sh
out=$(./build/mac-arm64/zen-native build dev/examples/zen_example/build.z -o build)
"$out/targets/stats/stats"
```

```text
Lines ##
Words ######
```

[build.z](build.z) exposes the entire `src` tree. [main.z](src/main.z) selects two
public functions with `@pkg.local`. [words.z](src/text/words.z) selects a specific
module with `@pkg.local.ascii`.

The build calls `packages.fetch()` to bind the names in [packages.z](packages.z).
`@pkg.remote.chart` uses the vendored [bar.z](vendor/bar.z), so this example runs
offline. Try changing the sample text in `main.z` and rebuilding.
