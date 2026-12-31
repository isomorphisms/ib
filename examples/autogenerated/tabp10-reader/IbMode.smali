.class public final Lacceptance/presentation/IbMode;
.super Landroid/app/Instrumentation;
.implements Landroid/view/ViewTreeObserver$OnDrawListener;
.implements Ljava/lang/Runnable;

# Observer only. Never packaged in IB. UiModeManager NIGHT_NO/YES are 1/2.
.field private requested:I
.field private volatile current:Landroid/app/Activity;
.field private volatile drawn:Landroid/app/Activity;
.field private volatile invalid:Z
.field private volatile source:Ljava/lang/String;

.method public constructor <init>()V
    .locals 0
    invoke-direct {p0}, Landroid/app/Instrumentation;-><init>()V
    return-void
.end method

.method public onCreate(Landroid/os/Bundle;)V
    .locals 2
    const-string v0, "night"
    invoke-virtual {p1, v0}, Landroid/os/Bundle;->getString(Ljava/lang/String;)Ljava/lang/String;
    move-result-object v0
    invoke-static {v0}, Ljava/lang/Integer;->parseInt(Ljava/lang/String;)I
    move-result v1
    iput v1, p0, Lacceptance/presentation/IbMode;->requested:I
    invoke-virtual {p0}, Landroid/app/Instrumentation;->start()V
    return-void
.end method

.method public callActivityOnResume(Landroid/app/Activity;)V
    .locals 1
    invoke-super {p0, p1}, Landroid/app/Instrumentation;->callActivityOnResume(Landroid/app/Activity;)V
    iput-object p1, p0, Lacceptance/presentation/IbMode;->current:Landroid/app/Activity;
    invoke-virtual {p1}, Landroid/app/Activity;->getWindow()Landroid/view/Window;
    move-result-object v0
    invoke-virtual {v0}, Landroid/view/Window;->getDecorView()Landroid/view/View;
    move-result-object v0
    invoke-virtual {v0}, Landroid/view/View;->getViewTreeObserver()Landroid/view/ViewTreeObserver;
    move-result-object v0
    invoke-virtual {v0, p0}, Landroid/view/ViewTreeObserver;->addOnDrawListener(Landroid/view/ViewTreeObserver$OnDrawListener;)V
    return-void
.end method

.method private static night(Landroid/content/res/Resources;)I
    .locals 1
    invoke-virtual {p0}, Landroid/content/res/Resources;->getConfiguration()Landroid/content/res/Configuration;
    move-result-object v0
    iget v0, v0, Landroid/content/res/Configuration;->uiMode:I
    and-int/lit8 v0, v0, 0x30
    shr-int/lit8 v0, v0, 4
    return v0
.end method

.method private agrees(Landroid/app/Activity;)Z
    .locals 3
    iget v0, p0, Lacceptance/presentation/IbMode;->requested:I
    const-string v1, "uimode"
    invoke-virtual {p1, v1}, Landroid/app/Activity;->getSystemService(Ljava/lang/String;)Ljava/lang/Object;
    move-result-object v1
    check-cast v1, Landroid/app/UiModeManager;
    invoke-virtual {v1}, Landroid/app/UiModeManager;->getNightMode()I
    move-result v1
    if-ne v1, v0, :bad
    invoke-static {}, Landroid/content/res/Resources;->getSystem()Landroid/content/res/Resources;
    move-result-object v1
    invoke-static {v1}, Lacceptance/presentation/IbMode;->night(Landroid/content/res/Resources;)I
    move-result v1
    if-ne v1, v0, :bad
    invoke-virtual {p1}, Landroid/app/Activity;->getResources()Landroid/content/res/Resources;
    move-result-object v1
    invoke-static {v1}, Lacceptance/presentation/IbMode;->night(Landroid/content/res/Resources;)I
    move-result v1
    if-ne v1, v0, :bad
    const/4 v2, 1
    return v2
  :bad
    const/4 v2, 0
    return v2
.end method

# Latch any wrong-mode draw from the first draw onward, even if it later settles.
.method public onDraw()V
    .locals 2
    iget-object v0, p0, Lacceptance/presentation/IbMode;->current:Landroid/app/Activity;
    invoke-direct {p0, v0}, Lacceptance/presentation/IbMode;->agrees(Landroid/app/Activity;)Z
    move-result v1
    if-nez v1, :ok
    const/4 v1, 1
    iput-boolean v1, p0, Lacceptance/presentation/IbMode;->invalid:Z
  :ok
    iget-object v1, p0, Lacceptance/presentation/IbMode;->drawn:Landroid/app/Activity;
    if-eq v1, v0, :done
    iput-object v0, p0, Lacceptance/presentation/IbMode;->drawn:Landroid/app/Activity;
    const-string v1, "first-draw"
    invoke-direct {p0, v0, v1}, Lacceptance/presentation/IbMode;->record(Landroid/app/Activity;Ljava/lang/String;)V
  :done
    return-void
.end method

.method private record(Landroid/app/Activity;Ljava/lang/String;)V
    .locals 4
    new-instance v0, Landroid/os/Bundle;
    invoke-direct {v0}, Landroid/os/Bundle;-><init>()V
    const-string v1, "stage"
    invoke-virtual {v0, v1, p2}, Landroid/os/Bundle;->putString(Ljava/lang/String;Ljava/lang/String;)V
    const-string v1, "uimode"
    invoke-virtual {p1, v1}, Landroid/app/Activity;->getSystemService(Ljava/lang/String;)Ljava/lang/Object;
    move-result-object v2
    check-cast v2, Landroid/app/UiModeManager;
    invoke-virtual {v2}, Landroid/app/UiModeManager;->getNightMode()I
    move-result v2
    invoke-virtual {v0, v1, v2}, Landroid/os/Bundle;->putInt(Ljava/lang/String;I)V
    const-string v1, "system"
    invoke-static {}, Landroid/content/res/Resources;->getSystem()Landroid/content/res/Resources;
    move-result-object v2
    invoke-static {v2}, Lacceptance/presentation/IbMode;->night(Landroid/content/res/Resources;)I
    move-result v2
    invoke-virtual {v0, v1, v2}, Landroid/os/Bundle;->putInt(Ljava/lang/String;I)V
    const-string v1, "activity"
    invoke-virtual {p1}, Landroid/app/Activity;->getResources()Landroid/content/res/Resources;
    move-result-object v2
    invoke-static {v2}, Lacceptance/presentation/IbMode;->night(Landroid/content/res/Resources;)I
    move-result v2
    invoke-virtual {v0, v1, v2}, Landroid/os/Bundle;->putInt(Ljava/lang/String;I)V
    const/4 v3, 1
    invoke-virtual {p0, v3, v0}, Landroid/app/Instrumentation;->sendStatus(ILandroid/os/Bundle;)V
    return-void
.end method

.method private check(Landroid/app/Activity;I)V
    .locals 2
    iget-boolean v0, p0, Lacceptance/presentation/IbMode;->invalid:Z
    if-nez v0, :wrong
    invoke-direct {p0, p1}, Lacceptance/presentation/IbMode;->agrees(Landroid/app/Activity;)Z
    move-result v0
    if-eqz v0, :wrong
    iget-object v0, p0, Lacceptance/presentation/IbMode;->current:Landroid/app/Activity;
    if-ne p1, v0, :stale
    iget-object v0, p0, Lacceptance/presentation/IbMode;->drawn:Landroid/app/Activity;
    if-ne p1, v0, :stale
    invoke-virtual {p1}, Landroid/app/Activity;->isDestroyed()Z
    move-result v0
    if-nez v0, :stale
    invoke-virtual {p1}, Landroid/app/Activity;->isChangingConfigurations()Z
    move-result v0
    if-nez v0, :stale
    invoke-virtual {p1}, Landroid/app/Activity;->getResources()Landroid/content/res/Resources;
    move-result-object v0
    invoke-virtual {v0}, Landroid/content/res/Resources;->getConfiguration()Landroid/content/res/Configuration;
    move-result-object v0
    iget v0, v0, Landroid/content/res/Configuration;->orientation:I
    if-ne v0, p2, :stale
    return-void
  :wrong
    const-string v0, "IB service or effective resource mode mismatch"
    goto :fail
  :stale
    const-string v0, "IB stale Activity or incorrect orientation"
  :fail
    new-instance v1, Ljava/lang/AssertionError;
    invoke-direct {v1, v0}, Ljava/lang/AssertionError;-><init>(Ljava/lang/Object;)V
    throw v1
.end method

.method private frame(Landroid/app/Activity;ILjava/lang/String;)V
    .locals 5
    invoke-direct {p0, p1, p2}, Lacceptance/presentation/IbMode;->check(Landroid/app/Activity;I)V
    invoke-virtual {p0}, Landroid/app/Instrumentation;->getUiAutomation()Landroid/app/UiAutomation;
    move-result-object v0
    invoke-virtual {v0}, Landroid/app/UiAutomation;->takeScreenshot()Landroid/graphics/Bitmap;
    move-result-object v0
    invoke-direct {p0, p1, p2}, Lacceptance/presentation/IbMode;->check(Landroid/app/Activity;I)V
    invoke-direct {p0, p1, p3}, Lacceptance/presentation/IbMode;->record(Landroid/app/Activity;Ljava/lang/String;)V
    const/4 v1, 0
    invoke-virtual {p1, v1}, Landroid/app/Activity;->getExternalFilesDir(Ljava/lang/String;)Ljava/io/File;
    move-result-object v1
    new-instance v2, Ljava/io/File;
    invoke-direct {v2, v1, p3}, Ljava/io/File;-><init>(Ljava/io/File;Ljava/lang/String;)V
    new-instance v1, Ljava/io/FileOutputStream;
    invoke-direct {v1, v2}, Ljava/io/FileOutputStream;-><init>(Ljava/io/File;)V
    sget-object v2, Landroid/graphics/Bitmap$CompressFormat;->PNG:Landroid/graphics/Bitmap$CompressFormat;
    const/16 v3, 100
    invoke-virtual {v0, v2, v3, v1}, Landroid/graphics/Bitmap;->compress(Landroid/graphics/Bitmap$CompressFormat;ILjava/io/OutputStream;)Z
    move-result v4
    invoke-virtual {v1}, Ljava/io/FileOutputStream;->close()V
    invoke-virtual {v0}, Landroid/graphics/Bitmap;->recycle()V
    if-nez v4, :done
    new-instance v0, Ljava/lang/AssertionError;
    const-string v1, "IB mode capture failed"
    invoke-direct {v0, v1}, Ljava/lang/AssertionError;-><init>(Ljava/lang/Object;)V
    throw v0
  :done
    return-void
.end method

# Read only IB's own projection fields, in the observer process on the UI
# thread. Reflow can change the displayed spelling and the number of rows.
.method private static field(Ljava/lang/Object;Ljava/lang/String;)Ljava/lang/Object;
    .locals 2
    invoke-virtual {p0}, Ljava/lang/Object;->getClass()Ljava/lang/Class;
    move-result-object v0
    invoke-virtual {v0, p1}, Ljava/lang/Class;->getDeclaredField(Ljava/lang/String;)Ljava/lang/reflect/Field;
    move-result-object v0
    const/4 v1, 1
    invoke-virtual {v0, v1}, Ljava/lang/reflect/Field;->setAccessible(Z)V
    invoke-virtual {v0, p0}, Ljava/lang/reflect/Field;->get(Ljava/lang/Object;)Ljava/lang/Object;
    move-result-object v0
    return-object v0
.end method

.method public run()V
    .locals 7
    # Never carry the previous Activity's observation across an unready draw.
    const/4 v0, 0
    iput-object v0, p0, Lacceptance/presentation/IbMode;->source:Ljava/lang/String;
    iget-object v0, p0, Lacceptance/presentation/IbMode;->current:Landroid/app/Activity;
    const v1, 0x7f030000
    invoke-virtual {v0, v1}, Landroid/app/Activity;->findViewById(I)Landroid/view/View;
    move-result-object v0
    if-eqz v0, :pending
    check-cast v0, Landroid/widget/TextView;
    invoke-virtual {v0}, Landroid/view/View;->isShown()Z
    move-result v1
    if-eqz v1, :pending
    const-string v1, "projection"
    invoke-static {v0, v1}, Lacceptance/presentation/IbMode;->field(Ljava/lang/Object;Ljava/lang/String;)Ljava/lang/Object;
    move-result-object v5
    if-eqz v5, :pending
    const-string v1, "displayText"
    invoke-static {v5, v1}, Lacceptance/presentation/IbMode;->field(Ljava/lang/Object;Ljava/lang/String;)Ljava/lang/Object;
    move-result-object v6
    invoke-virtual {v0}, Landroid/widget/TextView;->getText()Ljava/lang/CharSequence;
    move-result-object v1
    invoke-interface {v1}, Ljava/lang/CharSequence;->toString()Ljava/lang/String;
    move-result-object v1
    invoke-virtual {v1, v6}, Ljava/lang/String;->equals(Ljava/lang/Object;)Z
    move-result v6
    if-eqz v6, :pending
    const-string v0, "sourceText"
    invoke-static {v5, v0}, Lacceptance/presentation/IbMode;->field(Ljava/lang/Object;Ljava/lang/String;)Ljava/lang/Object;
    move-result-object v0
    check-cast v0, Ljava/lang/String;
    const-string v2, "coordinatesText"
    invoke-static {v5, v2}, Lacceptance/presentation/IbMode;->field(Ljava/lang/Object;Ljava/lang/String;)Ljava/lang/Object;
    move-result-object v2
    check-cast v2, Ljava/lang/String;
    if-eqz v0, :pending
    if-eqz v2, :pending
    const/4 v3, 0
    invoke-virtual {v1}, Ljava/lang/String;->length()I
    move-result v4
    # The full UTF-16 selection must reconstruct the entire source through
    # IB's checked coordinate map, including hidden and mandatory characters.
    invoke-static {v0, v1, v2, v3, v4}, LIdric/Generated;->copy_reader_selection(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;II)Ljava/lang/String;
    move-result-object v5
    invoke-virtual {v0, v5}, Ljava/lang/String;->equals(Ljava/lang/Object;)Z
    move-result v6
    if-eqz v6, :pending
    iput-object v5, p0, Lacceptance/presentation/IbMode;->source:Ljava/lang/String;
  :pending
    return-void
.end method

.method private settle()V
    .locals 2
    invoke-virtual {p0}, Landroid/app/Instrumentation;->waitForIdleSync()V
    const-wide/16 v0, 1500
    invoke-static {v0, v1}, Landroid/os/SystemClock;->sleep(J)V
    return-void
.end method

.method public onStart()V
    .locals 10
  :begin
    new-instance v0, Landroid/content/Intent;
    invoke-direct {v0}, Landroid/content/Intent;-><init>()V
    const-string v1, "org.isomorphisms.ib.prepaint"
    const-string v2, "Idric.Generated"
    invoke-virtual {v0, v1, v2}, Landroid/content/Intent;->setClassName(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;
    const-string v1, "android.intent.action.MAIN"
    invoke-virtual {v0, v1}, Landroid/content/Intent;->setAction(Ljava/lang/String;)Landroid/content/Intent;
    const v1, 0x10000000
    invoke-virtual {v0, v1}, Landroid/content/Intent;->addFlags(I)Landroid/content/Intent;
    invoke-virtual {p0, v0}, Landroid/app/Instrumentation;->startActivitySync(Landroid/content/Intent;)Landroid/app/Activity;
    move-result-object v0
    invoke-direct {p0}, Lacceptance/presentation/IbMode;->settle()V
    const/4 v1, 1
    const-string v2, "ib-portrait.png"
    invoke-direct {p0, v0, v1, v2}, Lacceptance/presentation/IbMode;->frame(Landroid/app/Activity;ILjava/lang/String;)V
    new-instance v3, Lacceptance/presentation/IbUiTask;
    invoke-direct {v3, v0}, Lacceptance/presentation/IbUiTask;-><init>(Landroid/app/Activity;)V
    const/4 v4, 0
  :phase
    iput v4, v3, Lacceptance/presentation/IbUiTask;->phase:I
    invoke-virtual {p0, v3}, Landroid/app/Instrumentation;->runOnMainSync(Ljava/lang/Runnable;)V
    invoke-direct {p0}, Lacceptance/presentation/IbMode;->settle()V
    invoke-direct {p0, v0, v1}, Lacceptance/presentation/IbMode;->check(Landroid/app/Activity;I)V
    if-ne v4, v1, :next
    const-string v2, "ib-history.png"
    invoke-direct {p0, v0, v1, v2}, Lacceptance/presentation/IbMode;->frame(Landroid/app/Activity;ILjava/lang/String;)V
  :next
    add-int/lit8 v4, v4, 1
    const/4 v5, 5
    if-lt v4, v5, :phase
    const-string v2, "ib-selected.png"
    invoke-direct {p0, v0, v1, v2}, Lacceptance/presentation/IbMode;->frame(Landroid/app/Activity;ILjava/lang/String;)V
    invoke-virtual {p0, p0}, Landroid/app/Instrumentation;->runOnMainSync(Ljava/lang/Runnable;)V
    iget-object v6, p0, Lacceptance/presentation/IbMode;->source:Ljava/lang/String;
    if-eqz v6, :bad_projection
    invoke-virtual {v6}, Ljava/lang/String;->isEmpty()Z
    move-result v5
    if-nez v5, :bad_projection
    invoke-virtual {p0}, Landroid/app/Instrumentation;->getUiAutomation()Landroid/app/UiAutomation;
    move-result-object v3
    invoke-virtual {v3, v1}, Landroid/app/UiAutomation;->setRotation(I)Z
    move-result v4
    if-eqz v4, :bad_rotation
    const/4 v5, 0
    const/16 v7, 8
  :wait
    invoke-direct {p0}, Lacceptance/presentation/IbMode;->settle()V
    iget-object v4, p0, Lacceptance/presentation/IbMode;->drawn:Landroid/app/Activity;
    if-eq v4, v0, :again
    invoke-virtual {p0, p0}, Landroid/app/Instrumentation;->runOnMainSync(Ljava/lang/Runnable;)V
    iget-object v5, p0, Lacceptance/presentation/IbMode;->source:Ljava/lang/String;
    if-eqz v5, :again
    invoke-virtual {v6, v5}, Ljava/lang/String;->equals(Ljava/lang/Object;)Z
    move-result v8
    if-nez v8, :rotated
  :again
    add-int/lit8 v7, v7, -1
    if-gtz v7, :wait
    if-eq v4, v0, :bad_rotation
    if-eqz v5, :bad_projection
    const-string v2, "IB recreated a reader with different source text"
    goto :bad
  :bad_projection
    const-string v2, "IB displayed reader has no matching checked source selection"
    goto :bad
  :bad_rotation
    const-string v2, "IB did not redraw a new Activity after rotation"
  :bad
    new-instance v1, Ljava/lang/AssertionError;
    invoke-direct {v1, v2}, Ljava/lang/AssertionError;-><init>(Ljava/lang/Object;)V
    throw v1
  :rotated
    const/4 v1, 2
    const-string v2, "ib-landscape.png"
    invoke-direct {p0, v4, v1, v2}, Lacceptance/presentation/IbMode;->frame(Landroid/app/Activity;ILjava/lang/String;)V
    invoke-virtual {p0, p0}, Landroid/app/Instrumentation;->runOnMainSync(Ljava/lang/Runnable;)V
    iget-object v5, p0, Lacceptance/presentation/IbMode;->source:Ljava/lang/String;
    invoke-virtual {v6, v5}, Ljava/lang/String;->equals(Ljava/lang/Object;)Z
    move-result v8
    if-eqz v8, :bad_projection
    const-string v2, "PASS IB service, system and Activity resources through first draw, History, selection and recreation"
    const/4 v3, -1
    goto :report
  :end
    .catch Ljava/lang/Throwable; {:begin .. :end} :failed
  :failed
    move-exception v0
    invoke-virtual {v0}, Ljava/lang/Throwable;->toString()Ljava/lang/String;
    move-result-object v2
    const/4 v3, 0
  :report
    new-instance v0, Landroid/os/Bundle;
    invoke-direct {v0}, Landroid/os/Bundle;-><init>()V
    const-string v1, "stream"
    invoke-virtual {v0, v1, v2}, Landroid/os/Bundle;->putString(Ljava/lang/String;Ljava/lang/String;)V
    invoke-virtual {p0, v3, v0}, Landroid/app/Instrumentation;->finish(ILandroid/os/Bundle;)V
    return-void
.end method
