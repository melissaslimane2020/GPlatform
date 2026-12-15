# Delivery guarantees
Synchronous Publish attempts each active listener in the dispatch snapshot once. It does not guarantee successful listener completion. Async PublishAsync guarantees only that the task was accepted into the process-local queue; it does not guarantee survival across process termination.

There is no exactly-once guarantee, persistent queue, acknowledgement protocol, automatic retry loop, or automatic DLQ transfer in this initial core. EventRetryPolicy computes bounded backoff delays and DeadLetterQueue stores caller-submitted failure records in memory; the application must explicitly connect those policies to its recovery flow.
