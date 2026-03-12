FROM ubuntu:noble
WORKDIR /usr/local/app

RUN apt-get update && apt-get install -y openjdk-17-jdk python3 pipx cmake ccache ninja-build wget git xz-utils

ENV PIPX_HOME="/opt/pipx"
ENV PIPX_BIN_DIR="/usr/local/bin"
ENV PIPX_MAN_DIR="/usr/local/share/man"
RUN pipx install 'conan'
RUN pipx install 'sdkmanager'

RUN conan profile detect

ENV DEPS="dependencies-android-arm64-v8a.tgz"
COPY CI/install_conan_dependencies.sh CI/install_conan_dependencies.sh
RUN DEPS_VERSION=$(grep '^RELEASE_TAG=' CI/install_conan_dependencies.sh | cut -d'"' -f2) && \
    echo "Using DEPS_VERSION=$DEPS_VERSION" && \
    wget --https-only --max-redirect=20 https://github.com/vcmi/vcmi-dependencies/releases/download/$DEPS_VERSION/$DEPS

RUN conan cache restore $DEPS
RUN rm $DEPS
RUN PROFILE_PATH=$(conan profile path default) && printf "\n[replace_requires]\nboost/*: boost/1.88.0\n" >> "$PROFILE_PATH"

# Use arm64 JDK path (M1 Mac native ARM64 Ubuntu)
ENV JAVA_HOME="/usr/lib/jvm/java-17-openjdk-arm64"
ENV ANDROID_HOME="/usr/lib/android-sdk"
ENV GRADLE_USER_HOME="/vcmi/.cache/gradle"
ENV SDK_VERSION="35"
ENV NDK_VERSION="29.0.14206865"

RUN sdkmanager --install "platform-tools" "platforms;android-$SDK_VERSION" "ndk;$NDK_VERSION"
RUN yes | sdkmanager --licenses

CMD ["sh", "-c", " \
    cd /vcmi ; \
    mkdir -p $GRADLE_USER_HOME ; \
    conan install . --output-folder=conan-generated --build=never --profile=dependencies/conan_profiles/android-64 --profile=dependencies/conan_profiles/base/android-system -c tools.android:ndk_path=$ANDROID_HOME/ndk/$NDK_VERSION && \
    cmake --preset android-daily-release -D ANDROIDDEPLOYQT_OPTIONS='' -D 'ANDROID_GRADLE_PROPERTIES=applicationIdSuffix=.daily;applicationLabel=VCMI daily dev;applicationVariant=daily' && \
    cmake --build --preset android-daily-release \
"]
