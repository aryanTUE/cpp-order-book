# Binance Docs
The following pages from the documentation look interesting:
- REST API
- WebSocket API
- WebSocket Streams
- SBE Market Data Streams

REST API is not what we want, except for snapshots. It is a standard HTTP request so has overhead on each call. WebSocket API, WebSocket Streams and SBE Market Data Streams are all based on persistent connection. 

However, primary purpose of WebSocket API is placing/cancelling orders or querying account info, indicated by required API key + signature for trading/account endpoints. So, we consider the last two in more detail. 

## WebSocket Streams
- Base endpoint: `wss://stream.binance.com:9443` or `wss://stream.binance.com:443`
- Streams can be accessed either in single raw stream or in a combined stream
- Raw streams accessed at `/ws/<streamName>`
- Combined streams accessed at `/stream?streams=<streamName1>/<streamName2>/<streamName3>`
- Combined stream events are wrapped as: `{"stream":"<streamName>","data":<rawPayload>}`
- All symbols for streams are lowercase
- Single connection is only valid for 24 hours; expect to be disconnected at the 24 hour mark
- WebSocket server sends a `ping frame` every 20 seconds
    - If WebSocket server does not receive `pong frame` back within a minute the connection is terminated
    - When receiving a ping, we must send a pong with a copy of the ping's payload ASAP
    - Unsolicited `pong frames` are allowed, but do not prevent disconnection. Recommendation: payload for these frames should be empty.
- Base endpoint: `wss://data-stream.binance.vision` can be subscribed to receive only market data messages. User data stream is not available (could be useful for us?)
- All time and timestamp related fields are milliseconds by default. Add parameter `timeUnit=MICROSECOND` or `timeUnit=microsecond` (e.g. `/stream?streams=btcusdt@trade&timeUnit=MICROSECOND`)
- WebSocket connections have a limit of 5  messages per second that we send 
- Message we send is:
    - A PING frame
    - A PONG frame
    - A JSON controlled message (e.g. subscribe, unsubscribe)
- A connection that goes beyond the limit will be disconnected; IPs that are repeatedly disconnected may be banned
- Single connection can listen to maximum 1024 streams
- Limit of 300 connections attempts every 5 minutes per IP
- `serverShutdown` event is sent when server is about to shut down: 
    ```
    {
        "e": "serverShutdown", // Event type
        "E": 1770123456789,    // Event time
        "T": 1770124000000     // Upcoming shutdown time
    }
    ```
- `id` is used as an identifier to uniquely identify messages going back and forth, following formats are accepted:
    - 64-bit signed integer
    - alphanumeric strings; max length 36
    - `null`
- In response if `result` is `null` this means request sent was a success for non-query requests (e.g. subscribing/unsubscribing)
    - Request:
        ```
        {
            "method": "SUBSCRIBE",
            "params": ["btcusdt@aggTrade", "btcusdt@depth"],
            "id": 1
        }
        ```
    - Response: 
    ```
        {
            "result": null,
            "id": 1
        }
    ```

## SBE Market Data Streams
- Base endpoint: `stream-sbe.binance.com` or `stream-sbe.binance.com:9443`
- Can use provided SBE schema for decoding schemes: https://developers.binance.com/en/docs/products/spot/sbe/schemas/stream_1_0.xml
- All symbols in stream names are lowercase 
- Subscription to single and multiple streams is same as WebSocket streams
- Single connection is only valid for 24 hours
- `serverShutdown` works identically to WebSocket streams
- All time and timestamp fields are in microseconds
- API key is required for access:
    - Only Ed25519 keys are allowed
    - API key must be in the `X-MBX-APIKEY` header when opening the connection. Timestamp and signature is not necessary.
    - No extra API key permissions are necessary
- Server pings and pongs work identical to WebSocket stream
- Subscription requests must be sent in JSON in WebSocket text frames; responses are received in JSON WebSocket text frames 
- `serverShutdown` events are received in JSON WebSocket text frames
- Market data events are received in SBE in WebSocket binary frames
- WebSocket connections have a limit of 5 requests per second
- Only messages from client are considered:
    - PING frame
    - PONG frame
    - Text frame with JSON control request
- Events pushed by the server are not rate-limited
- Connections that go beyond the limit will be closed. Repeatedly disconnected IPs may be banned.
- Single connection can listen to maximum of 1024 streams
- Limit of 300 connection attempts every 5 minutes per IP address
- Available streams:
    - Trades streams: Raw trade info, pushed in real-time
    - Best bid/ask streams: Uses auto-culling, when system is under high load, it may drop outdated events instead of queuing all events and delivering with a delay
        - E.g.: if a best bid/ask event is generated at time T2 when there is still an undelivered event queued at time T1 (where T1 < T2), the event for T1 is dropped, and the system will deliver only the event for T2. This is done on a per-symbol basis.
    - Diff. Depth Streams: incremental updates to the order book, pushed at regular intervals (most important for us I believe)
    - Partial book depth streams: snapshots of the top 5/10/20 levels, pushed at regular intervals   
- Additional SBE implementation FAQ: https://developers.binance.com/en/docs/products/spot/faqs/sbe_faq

## Managing a Local Order Book
1. Open WebSocket connection
2. Buffer the events received from the stream. Note the `U` of the first event we received.
3. Get a depth snapshot.
4. If `lastUpdateId` from snapshot is strictly less than `U` go back to step 3.
5. In buffered events, discard any event where `u <= lastUpdateId` of the snapshot. First buffered event should now have `lastUpdateId` within `[U; u]` range.
6. Set local order book to the snapshot. Its update ID is `lastUpdateId`.
7. Apply update procedure to all buffered events and then to all subsequent events received. 

Apply event to local order book as follows: 

1. Decide whether the update event can be applied:
    - If the event last update ID `u` is less than (alternatively we use `<=` because the event carries nothing new) update ID of local order book, ignore the event
    - If the event first update ID `U` is greater than update ID of local order book + 1, we have missed some events. Discard order book and restart.
    - Normally `U` of next event is equal to `u + 1` of the previous event
2. For each price level in bids `b` and asks `a` set the new quantity in the order book:
    - If price level does not exist in the order book, we insert it with new quantity
    - If quantity is zero, we remove the price level from the order book
3. Set order book update ID to the last update ID `u` in the processed event

Note that there is a lot of potential for unit testing here for various kinds of behavior. 

- Depth snapshots retrieved from API have a limit of 7500 price levels on each side. 

## Questions
- What does SBE schema give us? What format is the SBE market data converted to after decoding? In general how do we work with SBE data? This is important to understand so we can decide how we want to do the internal communication of the order book and how this would best connect to external sources.

## Learnings
- Come back to this when thinking about the bonus. 
