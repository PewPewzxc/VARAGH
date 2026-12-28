# Contributing to VARAGH

**VARAGH is not being maintained for the foreseeable future**, because Xteink's official firmware is
very good now. Version 1.6.0 is the last version for now. Bug reports, questions and pull requests may
never get an answer.

You are welcome to carry it on yourself. The code is under the [MIT licence](LICENSE):
you may copy, change and publish it, as long as the licence text and the
[notices for third-party parts](THIRD_PARTY_NOTICES.md) stay with it. Please use your own name and logo.

## Starting your own version

1. Fork the repository and follow [Getting started](docs/development/getting-started.md) to build it.
2. Read [Architecture](docs/development/architecture.md), then
   [Testing and debugging](docs/development/testing-debugging.md).
3. Point the update check at your own releases, or your readers will be offered VARAGH's:
   search `src/` for `PewPewzxc` (update check, language packs and extra card files).
4. To take fixes from CrossInk and CrossPoint, see
   [Keeping up with CrossInk](docs/varagh/UPSTREAM-SYNC.md).
5. Wording lives in `lib/I18n/translations`; see [i18n](docs/i18n.md).

If you publish a version that people can use, say so in the
[Discussions](https://github.com/PewPewzxc/VARAGH/discussions), so that others find it.
