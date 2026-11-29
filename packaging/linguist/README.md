# Submitting CommonML to GitHub Linguist

GitHub's repository language bar and `.cml` syntax highlighting are powered by
[github-linguist/linguist](https://github.com/github-linguist/linguist).
A repository cannot register a brand-new language name on GitHub solely from
`.gitattributes`—Linguist only recognizes languages listed in its upstream
`lib/linguist/languages.yml` (and generally requires ~200+ unique public GitHub
repositories using the extension).

## Included in this repository

1. [`.gitattributes`](../../.gitattributes) marks `*.cml` as `linguist-detectable=true` and marks C runtime/seed/build/docs artifacts as `linguist-vendored`, `linguist-generated`, or `linguist-documentation`.
2. [`editors/vscode/syntaxes/cml.tmLanguage.json`](../../editors/vscode/syntaxes/cml.tmLanguage.json) provides the TextMate grammar (`source.commonml`).
3. [`commonml-linguist.yml`](./commonml-linguist.yml) provides the `languages.yml` definition (with `heuristics.yml` note below because `.cml` is also used by Chemical Markup Language).

## Checklist for upstream `github-linguist/linguist` PR

- Add the `CommonML` entry from `commonml-linguist.yml` to `lib/linguist/languages.yml`.
- Add a disambiguation rule for `.cml` in `lib/linguist/heuristics.yml` (matching CommonML constructs such as `let `, `func(`, `type `, `import `, `-- ` vs XML `<?xml` / `<cml` for Chemical Markup Language).
- Reference `editors/vscode/syntaxes/cml.tmLanguage.json` in `grammars.yml`.
- Add sample `.cml` files from `examples/` under `samples/CommonML/`.
