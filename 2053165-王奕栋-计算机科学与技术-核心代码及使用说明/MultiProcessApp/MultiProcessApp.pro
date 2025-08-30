TEMPLATE = subdirs

# 定义子项目
SUBDIRS += \
    MainProcess \
    ChildProcess

# 设置依赖关系，主进程依赖子进程先编译完成
MainProcess.depends = ChildProcess

# 设置子项目目录
MainProcess.subdir = MainProcess
ChildProcess.subdir = ChildProcess
