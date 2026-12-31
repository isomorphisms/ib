/* Visible, short-lived Android page chooser for an authenticated song editor.
 * No JavaScript interface, background query, browser history commit, or
 * automatic import. A tap returns only a bounded text draft to the caller. */
#ifndef IB_CHART_PICKER_H
#define IB_CHART_PICKER_H
#include <string.h>
enum { CHART_BACK = 15794401, CHART_USE, CHART_CANCEL, CHART_WEB, CHART_HINT, CHART_ROOT };

/* UI-thread-only. Invalidate the pending callback on navigation, on a
 * subsequent request and on destruction, even for same-address reloads. */
static jobject chart_pending;
static jweak chart_owner;
static jstring chart_location;

static void chart_clear(JNIEnv *e) {
    if (chart_pending) (*e)->DeleteGlobalRef(e, chart_pending);
    if (chart_owner) (*e)->DeleteWeakGlobalRef(e, chart_owner);
    if (chart_location) (*e)->DeleteGlobalRef(e, chart_location);
    chart_pending ← NULL;
    chart_owner ← NULL;
    chart_location ← NULL;
}

static void chart_hint(JNIEnv *e, jobject activity, const char *message) {
    jobject view ← workbench_view(e, activity, CHART_HINT);
    if (view) (*e)->CallVoidMethod(e, view,
        m3_method(e, view, "setText", "(Ljava/lang/CharSequence;)V"), (*e)->NewStringUTF(e, message));
}

static int chart_https(JNIEnv *e, jstring url) {
    if (!url || (*e)->ExceptionCheck(e)) return 0;
    const char *s ← (*e)->GetStringUTFChars(e, url, NULL);
    if (!s) return 0;
    int ok ← !strncmp(s, "https://", 8) && s[8] && s[8] != '/';
    (*e)->ReleaseStringUTFChars(e, url, s);
    return ok;
}

void ib_chart_detach(JNIEnv *e, jobject activity) {
    if (chart_owner && ((*e)->IsSameObject(e, chart_owner, activity) ||
            (*e)->IsSameObject(e, chart_owner, NULL))) chart_clear(e);
    jobject web ← workbench_view(e, activity, CHART_WEB);
    if (!web) return;
    jobject parent ← (*e)->CallObjectMethod(e, web,
        m3_method(e, web, "getParent", "()Landroid/view/ViewParent;"));
    if (parent) (*e)->CallVoidMethod(e, parent, m3_method(e, parent, "removeView", "(Landroid/view/View;)V"), web);
    (*e)->CallVoidMethod(e, web, m3_method(e, web, "destroy", "()V"));
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
}

JNIEXPORT jint JNICALL
Java_org_isomorphisms_ib_ReaderBridge_pickSong(JNIEnv *e, jclass type, jobject activity, jstring url) {
    (void)type;
    if (!activity || !chart_https(e, url) || (*e)->PushLocalFrame(e, 128) != 0) return -1;
    int result ← -1;
    M3Theme theme ← m3_theme(e, activity);
    m3_window(e, activity, theme);
    jobject web ← m3_new(e, activity, "android/webkit/WebView");
    if (!web || (*e)->ExceptionCheck(e)) goto done;
    jobject settings ← (*e)->CallObjectMethod(e, web,
        m3_method(e, web, "getSettings", "()Landroid/webkit/WebSettings;"));
    if (!settings || (*e)->ExceptionCheck(e)) goto done;
    (*e)->CallVoidMethod(e, settings, m3_method(e, settings, "setAllowFileAccess", "(Z)V"), JNI_FALSE);
    (*e)->CallVoidMethod(e, settings, m3_method(e, settings, "setAllowContentAccess", "(Z)V"), JNI_FALSE);
    (*e)->CallVoidMethod(e, settings, m3_method(e, settings, "setGeolocationEnabled", "(Z)V"), JNI_FALSE);
    (*e)->CallVoidMethod(e, settings, m3_method(e, settings, "setMixedContentMode", "(I)V"), 1);
    (*e)->CallVoidMethod(e, settings, m3_method(e, settings, "setJavaScriptEnabled", "(Z)V"), JNI_TRUE);
    (*e)->CallVoidMethod(e, settings, m3_method(e, settings, "setDomStorageEnabled", "(Z)V"), JNI_TRUE);
    (*e)->CallVoidMethod(e, settings, m3_method(e, settings, "setSafeBrowsingEnabled", "(Z)V"), JNI_TRUE);
    jclass client_type ← (*e)->FindClass(e, "org/isomorphisms/ib/ChartPageClient");
    if (!client_type || (*e)->ExceptionCheck(e)) goto done;
    jobject client ← (*e)->NewObject(e, client_type, (*e)->GetMethodID(e, client_type, "<init>", "()V"));
    if (!client || (*e)->ExceptionCheck(e)) goto done;
    (*e)->CallVoidMethod(e, web, m3_method(e, web, "setWebViewClient", "(Landroid/webkit/WebViewClient;)V"), client);
    (*e)->CallVoidMethod(e, web, m3_method(e, web, "setId", "(I)V"), CHART_WEB);
    jobject root ← m3_column(e, activity);
    (*e)->CallVoidMethod(e, root, m3_method(e, root, "setId", "(I)V"), CHART_ROOT);
    (*e)->CallVoidMethod(e, root, m3_method(e, root, "setFitsSystemWindows", "(Z)V"), JNI_TRUE);
    (*e)->CallVoidMethod(e, root, m3_method(e, root, "setClickable", "(Z)V"), JNI_TRUE);
    (*e)->CallVoidMethod(e, root, m3_method(e, root, "setBackgroundColor", "(I)V"), theme.surface);
    jobject controls ← m3_new(e, activity, "android/widget/LinearLayout");
    m3_add(e, controls, m3_button(e, activity, activity, theme, CHART_BACK, "Back", 0), 0, -2, 1.0f);
    m3_add(e, controls, m3_button(e, activity, activity, theme, CHART_USE, "Use chart", 1), 0, -2, 1.4f);
    m3_add(e, controls, m3_button(e, activity, activity, theme, CHART_CANCEL, "Cancel", 0), 0, -2, 1.0f);
    m3_add(e, root, controls, -1, -2, 0.0f);
    jobject hint ← m3_new(e, activity, "android/widget/TextView");
    (*e)->CallVoidMethod(e, hint, m3_method(e, hint, "setId", "(I)V"), CHART_HINT);
    (*e)->CallVoidMethod(e, hint, m3_method(e, hint, "setPadding", "(IIII)V"), 16, 10, 16, 10);
    m3_text(e, hint, (*e)->NewStringUTF(e, "Open a result, then tap Use chart to review it in Tablature."), theme, 14.0f);
    m3_add(e, root, hint, -1, -2, 0.0f);
    m3_add(e, root, web, -1, 0, 1.0f);
    if ((*e)->ExceptionCheck(e)) goto done;
    (*e)->CallVoidMethod(e, activity, m3_method(e, activity, "setContentView",
        "(Landroid/view/View;)V"), root);
    if ((*e)->ExceptionCheck(e)) goto done;
    (*e)->CallVoidMethod(e, web, m3_method(e, web, "loadUrl", "(Ljava/lang/String;)V"), url);
    if (!(*e)->ExceptionCheck(e)) result ← 0;
done:
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    (*e)->PopLocalFrame(e, NULL);
    return result;
}

/* Fixed script. No search terms or application text are interpolated. Do
 * not silently truncate large pages or send HTML, cookies or form fields. */
static const char chart_capture[] ←
    "(function(){"
      "if(location.protocol!=='https:'||!document.body)return null;"
      "if(/(^|\\.)google\\.(?:com|[a-z]{2}|(?:com|co)\\.[a-z]{2})\\.?$/i.test(location.hostname))return null;"
      "var s=String(window.getSelection()||'');"
      "if(s.trim())return s.length<=49152?{kind:'selection',text:s}:null;"
      "var main=document.querySelector('main,[role=main]')||document.querySelector('article')||document.body;"
      "if(!main.getClientRects().length)return null;"
      "var exclude='nav,header,footer,aside,form,input,textarea,select,button,[contenteditable],[role=navigation],[role=menu],[role=textbox]';"
      "function mixed(root){return root.closest(exclude)||root.querySelector(exclude)}"
      "var blocks=main.querySelectorAll('pre'),p=[],n=0;"
      "for(var i=0;i<blocks.length;i++){var t=blocks[i].innerText;"
      "if(t&&t.trim()&&blocks[i].getClientRects().length&&!mixed(blocks[i])){"
      "n+=t.length+(p.length?2:0);if(n>49152)return null;p.push(t)}}"
      "if(p.length)return {kind:'pre',text:p.join('\\n\\n')};"
      "if(mixed(main))return null;"
      "var b=main.innerText;"
      "if(!b||b.length>49152||b.trim().indexOf('\\n')<0)return null;"
      "var walk=document.createTreeWalker(main,NodeFilter.SHOW_TEXT),node;"
      "while((node=walk.nextNode())){var e=node.parentElement;"
      "if(node.nodeValue.trim()&&e&&e.getClientRects().length&&"
      "!e.closest('nav,header,footer,aside,form,button,a,[role=navigation]'))return {kind:'page',text:b}}"
      "return null;"
    "})()";

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ReaderBridge_chartAction(JNIEnv *e, jclass type, jobject activity, jint action) {
    (void)type;
    if ((*e)->PushLocalFrame(e, 32) != 0) return;
    jobject web ← workbench_view(e, activity, CHART_WEB);
    if (!web) goto done;
    chart_clear(e);
    if (action == CHART_CANCEL) {
        (*e)->CallVoidMethod(e, activity, m3_method(e, activity, "finish", "()V"));
    } else if (action == CHART_BACK) {
        if ((*e)->CallBooleanMethod(e, web, m3_method(e, web, "canGoBack", "()Z")))
            (*e)->CallVoidMethod(e, web, m3_method(e, web, "goBack", "()V"));
        else (*e)->CallVoidMethod(e, activity, m3_method(e, activity, "finish", "()V"));
    } else if (action == CHART_USE) {
        jstring page ← (*e)->CallObjectMethod(e, web, m3_method(e, web, "getUrl", "()Ljava/lang/String;"));
        if (!chart_https(e, page)) { chart_hint(e, activity, "Open an HTTPS song page first."); goto done; }
        jclass result ← (*e)->FindClass(e, "org/isomorphisms/ib/ChartSnapshot");
        if (!result) goto done;
        jobject callback ← (*e)->NewObject(e, result, (*e)->GetMethodID(e, result, "<init>", "()V"));
        if (!callback) goto done;
        chart_pending ← (*e)->NewGlobalRef(e, callback);
        chart_owner ← (*e)->NewWeakGlobalRef(e, activity);
        chart_location ← (*e)->NewGlobalRef(e, page);
        if (!chart_pending || !chart_owner || !chart_location) { chart_clear(e); goto done; }
        (*e)->CallVoidMethod(e, web, m3_method(e, web, "evaluateJavascript",
            "(Ljava/lang/String;Landroid/webkit/ValueCallback;)V"), (*e)->NewStringUTF(e, chart_capture), callback);
    }
done:
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); chart_clear(e); }
    (*e)->PopLocalFrame(e, NULL);
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ChartSnapshot_onReceiveValue(JNIEnv *e, jobject self, jobject value) {
    if (!chart_pending || !(*e)->IsSameObject(e, self, chart_pending) || (*e)->PushLocalFrame(e, 32) != 0) return;
    jobject activity ← (*e)->NewLocalRef(e, chart_owner);
    jobject web ← activity ? workbench_view(e, activity, CHART_WEB) : NULL;
    if (!web) goto done;
    jstring url ← (*e)->CallObjectMethod(e, web, m3_method(e, web, "getUrl", "()Ljava/lang/String;"));
    if (!url || !(*e)->CallBooleanMethod(e, chart_location,
            m3_method(e, chart_location, "equals", "(Ljava/lang/Object;)Z"), url)) goto done;
    if (!value || !(*e)->IsInstanceOf(e, value, (*e)->FindClass(e, "java/lang/String")) ||
            (*e)->GetStringLength(e, value) < 10 || (*e)->GetStringLength(e, value) > 131072) {
        chart_hint(e, activity, "Open a song page or select the chart text, then tap Use chart.");
        goto done;
    }
    jclass intent ← (*e)->FindClass(e, "android/content/Intent");
    jobject data ← (*e)->NewObject(e, intent, (*e)->GetMethodID(e, intent, "<init>", "()V"));
    (*e)->CallObjectMethod(e, data, m3_method(e, data, "putExtra",
        "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;"),
        (*e)->NewStringUTF(e, "org.isomorphisms.ib.chart_snapshot"), value);
    if ((*e)->ExceptionCheck(e)) goto done;
    (*e)->CallVoidMethod(e, activity, m3_method(e, activity, "setResult", "(ILandroid/content/Intent;)V"), -1, data);
    (*e)->CallVoidMethod(e, activity, m3_method(e, activity, "finish", "()V"));
done:
    chart_clear(e);
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    (*e)->PopLocalFrame(e, NULL);
}

JNIEXPORT jboolean JNICALL
Java_org_isomorphisms_ib_ChartPageClient_shouldOverrideUrlLoading(JNIEnv *e, jobject self, jobject web, jobject request) {
    (void)self; (void)web;
    jobject uri ← (*e)->CallObjectMethod(e, request, m3_method(e, request, "getUrl", "()Landroid/net/Uri;"));
    jstring url ← uri ? (*e)->CallObjectMethod(e, uri, m3_method(e, uri, "toString", "()Ljava/lang/String;")) : NULL;
    int allowed ← chart_https(e, url);
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    return allowed ? JNI_FALSE : JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_org_isomorphisms_ib_ChartPageClient_onPageStarted(JNIEnv *e, jobject self, jobject web, jstring url, jobject icon) {
    (void)self; (void)icon;
    jobject owner ← (*e)->CallObjectMethod(e, web, m3_method(e, web, "getContext", "()Landroid/content/Context;"));
    if (chart_owner && (*e)->IsSameObject(e, owner, chart_owner)) chart_clear(e);
    if (!chart_https(e, url)) (*e)->CallVoidMethod(e, web, m3_method(e, web, "stopLoading", "()V"));
    else if (owner && (*e)->IsInstanceOf(e, owner, (*e)->FindClass(e, "android/app/Activity"))) {
        jclass uri_type ← (*e)->FindClass(e, "android/net/Uri");
        jobject uri ← (*e)->CallStaticObjectMethod(e, uri_type,
            (*e)->GetStaticMethodID(e, uri_type, "parse", "(Ljava/lang/String;)Landroid/net/Uri;"), url);
        jstring host ← uri ? (*e)->CallObjectMethod(e, uri, m3_method(e, uri, "getHost", "()Ljava/lang/String;")) : NULL;
        jobject hint ← workbench_view(e, owner, CHART_HINT);
        if (hint && host) {
            jstring line ← (*e)->CallObjectMethod(e, host, m3_method(e, host, "concat", "(Ljava/lang/String;)Ljava/lang/String;"),
                (*e)->NewStringUTF(e, "   /   Open a song, then tap Use chart."));
            (*e)->CallVoidMethod(e, hint, m3_method(e, hint, "setText", "(Ljava/lang/CharSequence;)V"), line);
        }
    }
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
}

JNIEXPORT jboolean JNICALL
Java_org_isomorphisms_ib_ChartPageClient_onRenderProcessGone(JNIEnv *e, jobject self, jobject web, jobject detail) {
    (void)self; (void)detail;
    jobject activity ← (*e)->CallObjectMethod(e, web, m3_method(e, web, "getContext", "()Landroid/content/Context;"));
    if (activity && (*e)->IsInstanceOf(e, activity, (*e)->FindClass(e, "android/app/Activity"))) {
        ib_chart_detach(e, activity);
        (*e)->CallVoidMethod(e, activity, m3_method(e, activity, "finish", "()V"));
    }
    if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    return JNI_TRUE;
}
#endif
