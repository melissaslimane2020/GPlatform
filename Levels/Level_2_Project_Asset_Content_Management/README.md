# Level 2: Project, Asset, and Content Management

## المستوى الثاني: إدارة المشاريع والأصول والمحتوى

This directory is the dedicated root for Level 2 systems responsible for project organization and lifecycle management, asset management, and content management.

ستُوضع هنا الأنظمة والملفات التابعة لإدارة المشاريع، وإدارة الأصول، وإدارة المحتوى ضمن المستوى الثاني.

## Authoritative systems

- `ProjectExport/` is the sole owner of distributable project packaging, dependency validation, SHA-256 manifests, integrity verification, and cancellable export jobs.
- `ProjectManagement/` owns project lifecycle, documents, recovery, persistence, and Timeline functionality; it consumes Project Export only through its public API when needed.
