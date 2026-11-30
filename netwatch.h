// Max Payne 3 KEX: passive record of what the game talks to.
//
// Reads the system's connection tables and logs every new TCP connection and UDP port that belongs to the game process
// or to a process the game started. It hooks nothing and sends nothing (no name lookups either), so it cannot change
// what the game does. An empty record over a session is the evidence that the session stayed offline.
#pragma once

namespace kex {

// Call about once a second. Returns how many new endpoints were logged.
int NetWatchSample();

// How many different endpoints on other computers the game has opened a TCP connection to so far, counting attempts.
int NetWatchRemoteCount();

// The same, counting only connections that were completed (the other side answered).
int NetWatchEstablishedCount();

}  // namespace kex
