# The native library calls into these classes by name (JNI): keep them and their members as they are.
-keep class com.andy.finstack.core.FinstackNative { *; }
-keep class com.andy.finstack.core.HttpBridge { *; }
-keep class com.andy.finstack.core.HttpResult { *; }
-keep class com.andy.finstack.core.SecretBridge { *; }
-keep class com.andy.finstack.core.StreamBridge { *; }
-keep class com.andy.finstack.core.StreamResult { *; }
-keep class com.andy.finstack.core.StreamRead { *; }
-keep class com.andy.finstack.core.EventBridge { *; }
