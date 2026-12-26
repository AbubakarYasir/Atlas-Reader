# Security Policy

## Which versions get fixes

The newest release on the [releases page](https://github.com/AbubakarYasir/Atlas-Reader/releases), today `2.0.0-beta.4`. Older betas and the earlier Flutter app get none.

## Report a security problem

**Please don't put the details, private documents or passwords in a public issue.**

Write to info@dereksol.com with "Atlas Reader security" in the subject. If you can't use e-mail, open an issue that only asks for a private way to reach us.

Helpful to include, when it is safe:

- affected Atlas version/commit;
- Windows version/platform;
- high-level issue category;
- reproducible steps using a synthetic/redacted fixture if possible;
- security impact;
- whether the issue involves document parsing, filesystem paths, PDF mutation, import/backup, migration, or packaging.

## Security scope

High-priority reports include:

- code execution or memory-safety defects reachable from an untrusted PDF/import;
- path traversal or unsafe shell invocation;
- security/permission bypass;
- password/secret leakage;
- silent mutation/invalidation of protected or signed documents contrary to Atlas policy;
- destructive overwrite of externally changed documents;
- backup/import/migration corruption that can destroy existing user data;
- dependency/package compromise affecting distributed Atlas binaries.

See the [security model](../docs/DATA_AND_SAFETY.md#security-model) for the engineering threat model.

## Research/testing guidance

Use copied, synthetic, or redistributable fixtures. Never test destructive behavior against irreplaceable user documents.

Atlas does not include or endorse password cracking, PDF restriction removal, or bypass of document security controls.

## Disclosure

We prefer coordinated disclosure after a fix or mitigation is available. Security fixes still require targeted regression/preservation testing before release, but critical issues may use an expedited release process.
