# Performance
Logging is asynchronous after Start and uses a bounded queue. Histograms bound retained samples while preserving aggregate count, sum, minimum and maximum. Metric snapshots copy the registry. Avoid expensive formatting and high-cardinality metric names on hot paths.
