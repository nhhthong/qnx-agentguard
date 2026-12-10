# Notes (format: see workflow.md)
D-1 | 2026-12-10 | decision | R11.4 | One branch and PR per ticket (`feature/{ticket-id}_{slug}`), not per phase: owner's choice at setup. Rejected: one PR per phase (SPEC.md, "Quy tắc cho agent triển khai").
D-2 | 2026-12-10 | decision | R11 | Spec source lives at `.work/source/SPEC.md` (private storage), not `docs/SPEC.md`: nothing from the skills reaches the public repo. Rejected: docs/SPEC.md. Revisit with O-1.
D-3 | 2026-12-10 | decision | R11.5 | supersedes D-2: storage is in-repo; spec at docs/SPEC.md, agent rules block in CLAUDE.md, .work/ committed. Rejected: private storage (owner's change at O-1).
