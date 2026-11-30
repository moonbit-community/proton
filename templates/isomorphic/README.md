# Proton App

An isomorphic MoonBit Todo app.

Create this template with `proton_cli new my-app --template isomorphic`,
or invoke `moon-new` directly:

```sh
moonx moonbit-community/moon-new my-app \
  --template moonbit-community/proton --branch main \
  --subdir templates/isomorphic
```

Direct invocation uses `--user <name>` instead of `--author <name>`.

- `shared/` defines the typed commands, events, and payloads used on both sides.
- `frontend/` is a Rabbita application built and served by Warren.
- `backend/` owns the in-memory Todo state and runs the Proton desktop runtime.

## Customize

Set a unique `identifier` and your `package.product_name` in `proton.project.json`
before distribution. Change the window title and dimensions in `backend/app/main.mbt`;
update frontend titles where applicable. The initial values are `Proton App`,
960 × 640 and `com.example.proton-app`.

## Setup

The structured `frontend.before_dev` command requires a CLI and application
runtime that support `program` and `args`. With the published 0.10.1 or
earlier tools, use `"before_dev": "warren dev --browser-entry main --direct --port 4300"`.
`dev`, `build`,
and `package` prepare the runtime and subprocess executable automatically.
Use optional `proton_cli setup` to prepare them in advance, including before
direct `moon` builds.

```sh
moon update
moon install moonbit-community/warren@0.4.5
```

## Check

```sh
moon check --target js,native --diagnostic-limit 80
```

## Dev

```sh
proton_cli dev
```

`dev` reads the required `proton.project.json`, starts Warren in `frontend/`,
waits for the development URL, then runs `backend/app`.

## Build

```sh
proton_cli build
```

`build` runs the installed Warren in `frontend/`, validates
`frontend/dist`, and builds `backend/app` for the native target.

```sh
proton_cli build -- --release
```

## Package

The top-level `identifier` is the application's canonical identity. The
`package` block contains the remaining static packaging metadata:

```json
{
  "identifier": "com.example.my-app",
  "package": {
    "product_name": "My App",
    "version": "0.1.0",
    "output": "dist"
  }
}
```

When `formats` is omitted, Proton selects the current host's default package
formats. Frontend commands run from `frontend.path`; paths inside them are
relative to that directory. Keep shell syntax appropriate to the host platform.
The [configuration reference](https://moonbit-community.github.io/proton/configuration/project.html)
describes the root platform overrides introduced in 0.7.0 and migration from 0.6.0.

Window behavior, the asset entry, single-instance handling, and renderer
permissions are declared by the Proton `App` builder in `backend/app/main.mbt`.

Inspect the resolved package plan, then create the current host's native
artifacts:

```sh
proton_cli package --dry-run
proton_cli package --release
```

## Layout

- `shared/todo_contract.mbt` is the cross-target contract source of truth.
- `frontend/main/main.mbt` handles Rabbita state, commands, and live events.
- `backend/todo/` owns state and typed command handlers.
- `backend/app/main.mbt` assembles and runs the application.
- `dist/` contains packaged application artifacts.

## Contract and state flow

Commands are bound explicitly in backend/todo/commands.mbt; the application
requires no code-generation build rule. Shared response enums distinguish
business rejection from transport failures.

Each ready window attaches its own event emitter and detaches it on close.
Writes return a business result and notify those explicit destinations that
the data changed. `moonbit-community/proton_rabbita/query` owns
listener-first initialization, cancellation, invalidation coalescing, and stale
completion guards. The Todo model contains only its draft and business error.
Input changes use set_input; refresh retries the read or a failed listener.
Loading and failure retain previous data with its original query input. This
package is part of Proton and receives fixes through dependency updates.

Run the generated backend and frontend regression tests with:

    moon -C backend test todo --target native
    moon -C frontend test --target js
