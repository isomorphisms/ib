/* Host replay. A captured HTTP response replaces the external transport.
 * IB's actual framing, ingress, retained store, owner, reader PFD and digest
 * paths run unmodified. No live Shizuku or physical-device claim. */
#define main original_ib_canonical_suite
#include "test_shizuku_frame_canonical.c"
#undef main
#include <inttypes.h>
static const char request_id[] ← "part64";
static const char expected[] ← "f52e1079c06b1442f338ad1098e32a800063d777c511a156e0dbbc102f2e85a8";
static void publish(const char *root, const char *headers_path, const char *body_path) {
    char arena_path[4096];
    int n ← snprintf(arena_path, sizeof(arena_path), "%s/responses.arena", root);
    assert(n > 0 && n < (int)sizeof(arena_path));
    assert(appendfat_arena_create(arena_path, 4194304) == 0);
    size_t hlen, len;
    const char *headers ← (const char *)read_observation(headers_path, 8192, &hlen);
    unsigned char *body ← read_observation(body_path, IB_READER_SOURCE_MAX_BYTES, &len);
    assert(!strncmp(headers, "HTTP/1.1 200 OK\r\n", 17));
    assert(strstr(headers, "\r\ncontent-length: 50903\r\n"));
    assert(strstr(headers, "\r\ncontent-type: text/html\r\n"));
    assert(!strstr(headers, "\r\ncontent-encoding:"));
    assert(!strstr(headers, "\r\ncontent-range:"));
    assert(!strstr(headers, "\r\ntransfer-encoding:"));
    assert(len == 50903U);
    for (size_t k ← 0; k < len; ++k) assert(body[k] < 128);
    char hash[65];
    ib_reader_sha256_hex(body, len, hash);
    assert(!strcmp(expected, hash));
    char fields[8193];
    url ← "http://www.wlym.com/antidummies/part64.html";
    metadata(fields, sizeof(fields), "text/html", url, 0, "valid", len);
    strcat(fields, "content_range\tabsent\ntransfer_decoding\tidentity\n");
    unsigned char *packet ← malloc(8193 + 27 + len);
    assert(packet);
    size_t total ← frame(packet, 8193 + 27 + len, fields, body, len);
    ib_ingress_arena publisher;
    assert(!ib_ingress_arena_init(&publisher, root));
    assert(committed(root) == 0);
    assert(!send_frame(&publisher, request_id, packet, total, 0, 0));
    assert(committed(root) == len);
    free(packet);
    free((void *)headers);
    free(body);
    puts("PASS retained full public HTTP response via framed ingress");
}
static void reopen_captured(const char *root, const char *body_path, const char *tsv_path) {
    ib_arena_source_owner owner;
    ib_arena_source_observations obs;
    ib_reader_source_ticket ticket;
    ib_reader_source source;
    int fd ← -1;
    assert(!ib_arena_source_owner_init(&owner, root));
    ib_arena_source_owner_want(&owner, 20);
    assert(ib_arena_source_owner_open_decode_input(&owner, request_id, 19, 19,
        &ticket, &obs, &fd) != 0 && fd == -1);
    assert(ib_arena_source_owner_open_decode_input(&owner, request_id, 18, 20,
        &ticket, &obs, &fd) != 0 && fd == -1);
    assert(!ib_arena_source_owner_open_decode_input(&owner, request_id, 19, 20,
        &ticket, &obs, &fd));
    assert(!obs.navigation_admitted && !strcmp(obs.charset, "UNOBSERVED"));
    assert(obs.utf8_valid);
    ib_reader_source_init(&source);
    ib_reader_source_want(&source, 20);
    assert(ib_reader_source_accept_fd(&source, &ticket, fd) == IB_READER_PFD_ACCEPTED);
    assert(!close(fd));
    assert(source.byte_count == 50903 && source.byte_count == ticket.byte_count);
    char observed[65];
    ib_reader_sha256_hex(source.bytes, source.byte_count, observed);
    assert(!strcmp(ticket.sha256_hex, observed) && !strcmp(expected, observed));
    FILE *reopened ← fopen(body_path, "wbx");
    assert(reopened && fwrite(source.bytes, 1, source.byte_count, reopened) == source.byte_count && !fclose(reopened));
    FILE *fields ← fopen(tsv_path, "wx");
    assert(fields);
    int printed ← fprintf(fields, "%s\t%" PRIu64 "\t%s\t%s\t%u\t%zu\t%s\t%s\t%s\t%s\t%s\t%s\tcomplete",
        obs.source_key, obs.source_generation, ticket.sha256_hex, observed,
        ticket.byte_count, source.byte_count, obs.requested_url, obs.resolved_url,
        obs.mime_type, obs.charset, obs.http_status, obs.utf8_valid ? "verified-utf8" : "invalid-utf8");
    assert(printed > 0 && !fclose(fields));
    ib_reader_source_clear(&source);
    puts("PASS reopened original through PFD after process exit with both stale generations rejected");
}
int main(int argc, char **argv) {
    assert(argc == 5);
    if (!strcmp(argv[1], "store")) publish(argv[2], argv[3], argv[4]);
    else { assert(!strcmp(argv[1], "reopen")); reopen_captured(argv[2], argv[3], argv[4]); }
    return 0;
}
