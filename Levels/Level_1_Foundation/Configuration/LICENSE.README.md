# Configuration LICENSE — Normative File Specification

**Document type:** File-level licensing and distribution contract  
**Applies to:** `Levels/Level_1_Foundation/Configuration/LICENSE`  
**Owning system:** Level 1 — Foundation / Configuration  
**Intended license identifier:** `MIT`  
**Status:** Target-state specification; this document is not itself a license grant.

## 1. Purpose and authority

The `LICENSE` file is the authoritative, human-readable statement of the license grant that applies to the Configuration system files within the scope explicitly established by the repository's maintainers and rights holders.

It is a legal notice, not product documentation, a build script, a dependency manifest, or a substitute for third-party notices. Its contents must be complete, unambiguous, internally consistent, and preserved in source distributions and binary redistributions wherever the applicable license requires it.

This README defines what the license file and its surrounding distribution process are required to be. It does not certify that every requirement is currently implemented, that every contributor's rights have been cleared, or that the repository as a whole has adopted one uniform license.

## 2. License identity and scope

If the rights holders have authorized MIT licensing for Configuration, the file must identify the license unambiguously as the **MIT License** and contain the complete, standard MIT grant and conditions, without shortened warranty language or omitted clauses.

The scope must be established explicitly:

- The presence of this file in the Configuration directory must not be interpreted as automatically licensing every other GPlatform level, module, repository tool, asset, sample, or third-party component.
- The repository root license policy, if one is adopted, must be consistent with module-level notices or explicitly describe permitted exceptions.
- A module-level notice must not silently override a different license attached to a separately owned component.
- Where the intended scope is broader than Configuration, the repository must publish a root-level license notice and define how module-specific notices relate to it.
- Where the scope is limited to Configuration, maintainers must ensure that package metadata and distribution notices do not describe it as a repository-wide grant.

A license decision is a rights-holder decision. Do not change the license identifier, copyright attribution, or scope solely to make files appear consistent.

## 3. Required contents of the LICENSE file

For an MIT-licensed Configuration module, the file must contain, in this order:

1. The exact title `MIT License`.
2. A truthful copyright notice identifying the relevant year or years and the copyright holder(s).
3. The complete MIT permission grant, including permission to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies.
4. The condition requiring the copyright and permission notices to accompany copies or substantial portions of the Software.
5. The complete warranty and liability disclaimer, including the phrases covering merchantability, fitness for a particular purpose, and non-infringement, followed by the complete limitation of liability.

The canonical MIT text must not be abbreviated, paraphrased, selectively edited, or replaced with a short statement such as "provided as is". Preserve the standard legal wording verbatim when using the MIT license.

### 3.1 Copyright attribution

The copyright line must identify the actual rights holder(s), not an assumed organization or a convenient project label.

- Use the year or year range appropriate to the copyrighted work and the project's attribution policy.
- Include contributor attribution only where the project has a defensible basis for doing so.
- Do not imply that a contributor has transferred copyright or granted rights that they have not granted.
- Preserve required existing notices in files and imported code.
- If ownership is shared or uncertain, resolve that uncertainty with the rights holders before publishing or changing the notice.

The phrase `GPlatform contributors` must only be used if the project has adopted that attribution as accurate and authorized.

### 3.2 Completeness of the MIT disclaimer

The final disclaimer must be the full MIT wording. In particular, it must not stop after `THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND.` and omit the remaining warranty exclusions and liability limitation.

A shortened disclaimer is not an acceptable replacement for the complete license text.

## 4. Relationship to the Configuration system

The license applies to the covered copyrighted software and accompanying documentation, subject to its actual scope. It does not define or change Configuration's technical contracts.

In particular, it does not:

- grant access to user configuration files, credentials, secrets, signing keys, or production data;
- authorize disclosure of secrets protected by Configuration's security model;
- waive authentication, authorization, privacy, retention, or data-protection requirements;
- grant rights to trademarks, product names, logos, or branding unless separately stated;
- grant patent rights beyond what the chosen license expressly provides;
- replace platform SDK, operating-system, compiler, or external service terms;
- grant rights to third-party code merely because Configuration links to, wraps, loads, or packages it.

Software licensing and runtime security are separate concerns. MIT licensing does not weaken Configuration's requirements for secret protection, authorization, auditing, secure persistence, validation, migration, or recovery.

## 5. Third-party components and notices

Every dependency must retain its own license and attribution obligations. The Configuration license must not be presented as relicensing third-party code.

The project must maintain an auditable dependency notice inventory containing, as applicable:

- dependency name and version;
- upstream project and source location;
- license identifier and the exact applicable license text or notice;
- modifications made by GPlatform;
- required copyright and attribution notices;
- source-distribution and binary-redistribution obligations;
- any exceptions, dual-license choice, or additional terms that apply.

The repository currently has a separate `ThirdPartyNotices/miniaudio-LICENSE.txt` notice. It must remain distinct from the Configuration license. Its alternative license terms must be handled according to the dependency's actual selection and the project's dependency policy; do not copy those terms into the Configuration LICENSE or claim that MIT covers miniaudio.

Before adding, upgrading, vendoring, or redistributing a dependency, verify its license from the authoritative upstream release or source package. A package-manager name or version alone is not proof of the applicable license.

## 6. Consistency across GPlatform

The repository must establish one documented licensing policy that explains:

- whether a root-level license exists and what it covers;
- whether modules may carry independent licenses;
- how exceptions and separately licensed subsystems are declared;
- how imported and vendored code is identified;
- which notice is authoritative when two files appear to conflict;
- who approves license changes and how approval is recorded.

Module notices must not contradict repository-level policy. Any discrepancy must be resolved deliberately, not hidden by copying one license over another.

In particular, the distinct notice currently present under EventBus must be reviewed by the repository's rights holders against the intended project-wide policy. This README does not reinterpret that notice or grant rights to EventBus.

## 7. Source and binary distribution requirements

Every release and package that contains covered Configuration files must preserve the applicable copyright and permission notices.

The release process must verify, as applicable:

- source archives contain the complete license text;
- installed development packages include the license and relevant third-party notices in a discoverable documentation or license directory;
- binary packages preserve required notices and provide a practical way for recipients to obtain them;
- generated archives do not omit notices through install rules, file filters, staging scripts, or packaging manifests;
- downstream package consumers can identify the license without relying on an online repository checkout;
- redistributed copies and substantial portions retain the required notices.

CMake install/export rules and release packaging must be checked independently. A file existing in the source tree does not prove that it is included in an installed package or release archive.

The exact destination is a packaging-policy decision, but it must be stable, documented, and consistent with the platform's package conventions. Do not place legal notices in a private build directory or a location that is discarded during packaging.

## 8. Encoding and file integrity

The `LICENSE` file must:

- be plain UTF-8 text (ASCII-compatible text is preferred for the canonical license wording);
- use stable, readable line endings;
- contain no generated build output, binary data, secrets, or machine-specific paths;
- preserve the complete legal text without truncation;
- remain independently readable without a documentation renderer;
- be reviewed as a legal-text change, not automatically reformatted by source-code tooling.

The adjacent README is explanatory documentation only. It must never be substituted for the actual LICENSE file.

## 9. Change control

Any change to the license name, grant, conditions, copyright holder, copyright years, or scope is a legal-policy change.

Such a change requires:

1. identification of the affected files and release artifacts;
2. confirmation from the relevant rights holders or authorized maintainers;
3. review of contributor and imported-code notices;
4. compatibility review for existing downstream recipients and releases;
5. updates to repository-level policy, package metadata, and third-party notices where necessary;
6. a focused commit whose message makes the licensing change explicit.

Do not silently convert a previously unlicensed or differently licensed module to MIT. Do not assume that a new notice retroactively changes the terms under which earlier versions were distributed.

## 10. Verification requirements

The license and packaging policy should be checked through repeatable, evidence-producing validation.

### 10.1 Text and scope checks

- Confirm the expected license identifier and complete canonical text.
- Confirm the copyright holder and dates against the project's rights records.
- Confirm that the stated scope matches the repository's approved licensing policy.
- Search for conflicting or missing module-level notices.
- Confirm that third-party notices remain separate and complete.

### 10.2 Distribution checks

- Build a source archive and inspect its contents.
- Install the Configuration package into a clean staging prefix.
- Inspect the staged installation for the license and required notices.
- Build or assemble each supported binary distribution and inspect its notice payload.
- Test a downstream package consumer where the packaging system supports it.
- Record the exact commands, environment, artifacts inspected, and results.

### 10.3 Evidence discipline

Distinguish clearly between:

- source inspection;
- static policy checks;
- package configuration;
- successful installation;
- archive-content verification;
- downstream-consumer validation.

A CMake configure or compile does not prove that legal notices are present in a distributed artifact. A test source file does not prove that the test was executed. Report only checks that were actually run and observed.

## 11. Acceptance criteria

The Configuration license file is acceptable only when all applicable criteria below are satisfied:

- [ ] The rights holder has authorized the selected license and scope.
- [ ] The license identifier is explicit and accurate.
- [ ] The copyright attribution is truthful and supported.
- [ ] The complete, unmodified standard license text is present.
- [ ] The scope is consistent with repository-level and module-level policy.
- [ ] Third-party components and notices remain independently identified.
- [ ] Source and binary distribution paths preserve all required notices.
- [ ] Installed package contents have been inspected, not merely inferred from CMake declarations.
- [ ] Licensing changes are reviewed and recorded as legal-policy changes.
- [ ] Verification results distinguish inspected, configured, built, installed, and distributed artifacts.

An unchecked criterion must be reported as unverified or not satisfied; it must not be represented as complete merely because this README describes it.

## 12. Ownership and maintenance

The Configuration maintainers own the technical placement and packaging integration of this file. The repository owner and relevant rights holders own the legal decision, license scope, and approval of legal-text changes.

When the Configuration module is renamed, moved, split, merged, or repackaged, maintainers must review the license path, scope, package installation, and notice references. The license must remain available wherever covered code is redistributed.

## 13. Explicit non-goals

This document does not:

- provide legal advice or determine copyright ownership;
- certify that GPlatform as a whole is MIT-licensed;
- convert EventBus or any other subsystem to MIT;
- select one of miniaudio's alternative licenses on behalf of the project;
- claim that the current CMake installation exports the license;
- claim that a release artifact has been audited;
- replace the actual `LICENSE` text.

## 14. Maintainer review checklist

Before approving a release, answer these questions with evidence:

1. Who owns the copyright in every covered contribution?
2. Who authorized the license grant and its exact scope?
3. Is the complete canonical license text present?
4. Do any nested modules carry separate or conflicting notices?
5. Are all third-party notices preserved with their corresponding components?
6. Does the installed package contain the required notices?
7. Do source and binary release artifacts preserve them?
8. Has the review been recorded without implying unperformed legal or technical validation?

**Governing principle:** the LICENSE file must state only rights that the relevant rights holders have actually authorized, and every distribution must preserve the notices required by those rights.
