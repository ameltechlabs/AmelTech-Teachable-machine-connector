#pragma once
struct MDNSStub { bool begin(const char *); void addService(const char *, const char *, int); };
extern MDNSStub MDNS;
