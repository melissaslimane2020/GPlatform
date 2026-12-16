# Level 2: Project, Asset, and Content Management

## المستوى الثاني: إدارة المشاريع والأصول والمحتوى

This directory is the dedicated root for Level 2 systems responsible for project organization and lifecycle management, asset management, and content management.

ستُوضع هنا الأنظمة والملفات التابعة لإدارة المشاريع، وإدارة الأصول، وإدارة المحتوى ضمن المستوى الثاني.

## Authoritative systems

- `ProjectManagement/` owns project lifecycle, documents, recovery, persistence, and Timeline functionality.
- Project distribution, package cooking, dependency-aware export, and package integrity are owned exclusively by `Levels/Level_6_Game_Runtime_and_Execution/GamePackagingAndCooker/`.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 2 may depend on systems in Level 2 and all lower levels (Levels 1 through 1). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
