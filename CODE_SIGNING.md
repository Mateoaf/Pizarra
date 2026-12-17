# Code signing policy · Política de firma

Free code signing provided by [SignPath.io](https://about.signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).

## What is signed

Only `Pizarra.exe`, as published in this repository's [releases](../../releases). It is built from the tagged source by the [`Compilar`](.github/workflows/compilar.yml) workflow on GitHub-hosted runners, and signed through SignPath without leaving that pipeline. Nothing built on a personal computer is signed.

The unsigned build is reproducible: `python build.py dist` on the same commit gives the same SHA-256 that the workflow shows in its run summary (from version 1.0.1 on; 1.0.0 predates the fix).

## Team roles

| Role | Members |
|---|---|
| Committers and reviewers | [Mateoaf](https://github.com/Mateoaf) |
| Approvers (each signing request is approved by hand) | [Mateoaf](https://github.com/Mateoaf) |

All members use multi-factor authentication on GitHub and SignPath.

## Privacy policy

This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it.

In fact, Pizarra has no network code at all: it imports no network library and opens no connection (checked by `tests/medidas.ps1`). Screen captures live only in memory unless the user saves them, and the local log (`%APPDATA%\Pizarra\registro.txt`) holds no texts, images or window titles.

---

**En español:** la firma es gratuita, de [SignPath.io](https://about.signpath.io/), con certificado de [SignPath Foundation](https://signpath.org/).
- Solo se firma el `Pizarra.exe` de las *releases*, compilado por GitHub Actions desde el código etiquetado, y cada firma se aprueba a mano.
- El programa no envía información a ningún sitio: no tiene código de red.
