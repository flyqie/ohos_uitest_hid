# UiTest_Agent_HID

## Project Build
```shell
mkdir -p "build"
pushd "build"
$OHOS_SDK/native/build-tools/cmake/bin/cmake -DCMAKE_TOOLCHAIN_FILE=$OHOS_SDK/native/build/cmake/ohos.toolchain.cmake \
        -G "Ninja" \
        -D OHOS_STL=c++_shared \
        -D OHOS_ARCH=x86_64 \
        -D OHOS_PLATFORM=OHOS \
        -D CMAKE_INSTALL_PREFIX="" \
        -D CMAKE_MAKE_PROGRAM=$OHOS_SDK/native/build-tools/cmake/bin/ninja \
        ..
cmake --build .
popd
```

## Usage
```shell
hdc tconn 172.16.0.156:5555
hdc file send libagent.so /data/local/tmp/agent.so

hdc shell "(pidof uitest | xargs -r kill -9) ; /system/bin/uitest start-daemon singleness"
hdc shell "hilog | grep UiTestKit"

hdc fport tcp:9000 tcp:9000
```
