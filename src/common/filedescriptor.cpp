/*
    SPDX-FileCopyrightText: 2022 Xaver Hugl <xaver.hugl@gmail.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "filedescriptor.h"

#include <utility>
namespace PLASMALOGIN {
FileDescriptor::FileDescriptor(int fd) : m_state(fllm_fd_new(fd),fllm_fd_free) {}
FileDescriptor::FileDescriptor(FileDescriptor &&other) = default;
FileDescriptor &FileDescriptor::operator=(FileDescriptor &&other) = default;
FileDescriptor::~FileDescriptor() = default;
bool FileDescriptor::isValid() const { return get()>=0; }
int FileDescriptor::get() const { return fllm_fd_get(m_state.get()); }
int FileDescriptor::take() { return fllm_fd_take(m_state.get()); }
void FileDescriptor::reset() { m_state.reset(); }
FileDescriptor FileDescriptor::duplicate() const { return FileDescriptor(fllm_fd_duplicate(m_state.get())); }
bool FileDescriptor::isClosed() const { return isClosed(get()); }
bool FileDescriptor::isReadable() const { return isReadable(get()); }
bool FileDescriptor::isClosed(int fd) { return fllm_fd_poll(fd,true); }
bool FileDescriptor::isReadable(int fd) { return fllm_fd_poll(fd,false); }
}
