# The engine finds its functions by class and method name.
-keep class app.viaro.Engine { native <methods>; }
# Readable crash reports; the code is public anyway.
-dontobfuscate
