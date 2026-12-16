# Storage and retention
FileSink appends to a configured path. RotatingFileSink renames numbered archives when the size threshold is exceeded. LogArchiveManager enumerates prefix-matched files. LogRetentionManager removes files older than maxAge or exceeding the total-byte budget.
