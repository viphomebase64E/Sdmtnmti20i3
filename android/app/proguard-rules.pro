# SDLActivity is loaded from libmain.so through JNI; keep it and the app's activity.
-keep class org.libsdl.app.** { *; }
-keep class org.tmnt2003.port.TMNTActivity { *; }
