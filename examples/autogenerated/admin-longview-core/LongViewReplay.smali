.class public final Lacceptance/LongViewReplay;
.super Ljava/lang/Object;

# Observer only. The APK supplies all task operations, including parsing.
.method private static read(Ljava/lang/String;)Ljava/lang/String;
    .locals 2
    new-instance v0, Ljava/io/File;
    invoke-direct {v0, p0}, Ljava/io/File;-><init>(Ljava/lang/String;)V
    invoke-virtual {v0}, Ljava/io/File;->toPath()Ljava/nio/file/Path;
    move-result-object v0
    invoke-static {v0}, Ljava/nio/file/Files;->readAllBytes(Ljava/nio/file/Path;)[B
    move-result-object v0
    new-instance v1, Ljava/lang/String;
    const-string p0, "UTF-8"
    invoke-direct {v1, v0, p0}, Ljava/lang/String;-><init>([BLjava/lang/String;)V
    return-object v1
.end method

.method private static equal(Ljava/lang/String;Ljava/lang/String;)V
    .locals 1
    invoke-virtual {p0, p1}, Ljava/lang/String;->equals(Ljava/lang/Object;)Z
    move-result v0
    if-nez v0, :ok
    new-instance v0, Ljava/lang/AssertionError;
    invoke-direct {v0}, Ljava/lang/AssertionError;-><init>()V
    throw v0
    :ok
    return-void
.end method

# Reopen the previous record, then attach the new renderer. Compare the
# entire serialized result with the next native-store checkpoint.
.method private static transition(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;
    .locals 2
    const/4 v0, 0x4
    invoke-static {p1, v0}, LIdric/Generated;->longview_field(Ljava/lang/String;I)Ljava/lang/String;
    move-result-object v0
    invoke-static {p0, v0}, LIdric/Generated;->longview_open(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;
    move-result-object v0
    const/4 v1, 0x5
    invoke-static {p1, v1}, LIdric/Generated;->longview_field(Ljava/lang/String;I)Ljava/lang/String;
    move-result-object v1
    invoke-static {v0, v1}, LIdric/Generated;->longview_attach(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;
    move-result-object v0
    invoke-static {v0, p1}, Lacceptance/LongViewReplay;->equal(Ljava/lang/String;Ljava/lang/String;)V
    return-object v0
.end method

# Report the identity of the callback's original task, not its recipient.
.method private static callback(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;
    .locals 10
    move-object v0, p0
    const/4 v1, 0x1
    const/4 v2, 0x0
    invoke-static {p1, v2}, LIdric/Generated;->longview_field(Ljava/lang/String;I)Ljava/lang/String;
    move-result-object v2
    const/4 v3, 0x1
    invoke-static {p1, v3}, LIdric/Generated;->longview_field(Ljava/lang/String;I)Ljava/lang/String;
    move-result-object v3
    const/4 v4, 0x2
    invoke-static {p1, v4}, LIdric/Generated;->longview_field(Ljava/lang/String;I)Ljava/lang/String;
    move-result-object v4
    const/4 v5, 0x4
    invoke-static {p1, v5}, LIdric/Generated;->longview_field(Ljava/lang/String;I)Ljava/lang/String;
    move-result-object v5
    const/4 v6, 0x5
    invoke-static {p1, v6}, LIdric/Generated;->longview_field(Ljava/lang/String;I)Ljava/lang/String;
    move-result-object v6
    const/4 v7, 0x0
    invoke-static {p1, v7}, LIdric/Generated;->longview_counter(Ljava/lang/String;I)I
    move-result v7
    const/4 v8, 0x1
    invoke-static {p1, v8}, LIdric/Generated;->longview_counter(Ljava/lang/String;I)I
    move-result v8
    const/4 v9, 0x2
    invoke-static {p1, v9}, LIdric/Generated;->longview_counter(Ljava/lang/String;I)I
    move-result v9
    invoke-static/range {v0 .. v9}, LIdric/Generated;->longview_observe(Ljava/lang/String;ILjava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;III)Ljava/lang/String;
    move-result-object v0
    return-object v0
.end method

.method private static current(Ljava/lang/String;)V
    .locals 2
    invoke-static {p0, p0}, Lacceptance/LongViewReplay;->callback(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;
    move-result-object v0
    const/16 v1, 0x9
    invoke-static {v0, v1}, LIdric/Generated;->longview_field(Ljava/lang/String;I)Ljava/lang/String;
    move-result-object v0
    const-string v1, "page-not-confirmed"
    invoke-static {v0, v1}, Lacceptance/LongViewReplay;->equal(Ljava/lang/String;Ljava/lang/String;)V
    return-void
.end method

.method public static main([Ljava/lang/String;)V
    .locals 5
    const/4 v0, 0x0
    aget-object v0, p0, v0
    invoke-static {v0}, Lacceptance/LongViewReplay;->read(Ljava/lang/String;)Ljava/lang/String;
    move-result-object v0
    const/4 v1, 0x1
    aget-object v1, p0, v1
    invoke-static {v1}, Lacceptance/LongViewReplay;->read(Ljava/lang/String;)Ljava/lang/String;
    move-result-object v1
    const/4 v2, 0x2
    aget-object v2, p0, v2
    invoke-static {v2}, Lacceptance/LongViewReplay;->read(Ljava/lang/String;)Ljava/lang/String;
    move-result-object v2
    invoke-static {v0, v1}, Lacceptance/LongViewReplay;->transition(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;
    move-result-object v1
    invoke-static {v1}, Lacceptance/LongViewReplay;->current(Ljava/lang/String;)V
    invoke-static {v1, v2}, Lacceptance/LongViewReplay;->transition(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;
    move-result-object v2
    invoke-static {v2, v1}, Lacceptance/LongViewReplay;->callback(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;
    move-result-object v3
    const-string v4, ""
    invoke-static {v3, v4}, Lacceptance/LongViewReplay;->equal(Ljava/lang/String;Ljava/lang/String;)V
    invoke-static {v2}, Lacceptance/LongViewReplay;->current(Ljava/lang/String;)V
    sget-object v3, Ljava/lang/System;->out:Ljava/io/PrintStream;
    const-string v4, "PASS checkpoint replay, stale renderer refused and current renderer accepted"
    invoke-virtual {v3, v4}, Ljava/io/PrintStream;->println(Ljava/lang/String;)V
    return-void
.end method
