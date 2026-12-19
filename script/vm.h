// Copyright (C) 2020-2026 Sami Väisänen
// Copyright (C) 2020-2026 Ensisoft http://www.ensisoft.com
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#pragma once

#include <cstddef>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include "script/arena.h"
#include "script/allocator.h"
#include "script/program.h"

namespace script
{
    // A typed register virtual machine that executes a verified program.
    //
    // The VM has a fixed size stack that is allocated up front, running
    // functions never allocates. Script errors (division by zero, stack
    // overflow, ...) are fatal. They print the script's call stack and abort,
    // the same way the engine treats its own programming errors.
    class VM
    {
    public:
        static constexpr size_t kDefaultArenaLimit = 4 * 1024 * 1024;

        // The arena limit is the most that a call can allocate for the values that it makes (see Arena),
        // for each VM.
        explicit VM(size_t stack_slots = 64 * 1024, size_t max_frames = 256, size_t arena_limit = kDefaultArenaLimit);
        ~VM();

        VM(const VM&) = delete;
        VM& operator=(const VM&) = delete;

        // Verify and load the program. The program must outlive the VM
        // (or until another program is loaded). Returns false on a verification
        // error and sets the error message.
        bool Load(const Program* program, std::string* error);

        // Reset the script variables to zero and run the program's
        // initializer, which sets the initial values of the variables.
        // Call this once after loading the program. A mistake in the script's
        // initializer (a script error, see TryCall) is a BUG here, use
        // TryInitialize when the script can be wrong.
        void Initialize();

        // Like Initialize but a script error is returned (false and the error
        // with the script's call stack) and not a BUG.
        bool TryInitialize(std::string* error);

        // Call a function in the loaded program. The number of arguments
        // must match the function. The result is the contents of the
        // first register of the function's frame when the function returns.
        // It's only meaningful if the function returns a value.
        //
        // The scripts are content and they are wrong sometimes: a script that does
        // something that it must not (uses a nil object, runs out of stack, a native
        // finds its arguments unacceptable, ...) has a script error. The call is
        // stopped and false is returned with the error, which includes the script's
        // call stack with the names of the scripts and the lines. That is not a mistake
        // of the engine. The script is halted and the host reports the error. Only
        // the script's own state (its variables) is as it was left when it stopped.
        // After a script error the VM can only be destroyed, which is always safe
        // (the objects that the script made are destroyed too). Calling the VM
        // again is not supported and the result is undefined.
        //
        // The strings that the script makes while it runs (also the result,
        // when it is a string) are valid until the next call. A string that
        // is needed longer must be copied.
        bool TryCall(uint32_t function, const Slot* args, size_t num_args, Slot* result, std::string* error);

        // Like TryCall but a script error is a BUG (the process aborts with the
        // error). For the hosts and the tests that don't expect the script to fail.
        Slot Call(uint32_t function, const Slot* args, size_t num_args);

        Slot Call(uint32_t function, std::initializer_list<Slot> args)
        { return Call(function, args.begin(), args.size()); }

        Slot Call(uint32_t function)
        { return Call(function, nullptr, 0); }

        // Clear the script variables that hold a weak reference to an object that
        // is gone (nil is stored instead). The host calls this when the objects
        // can have been deleted, for example for the entities at the end of the
        // update loop, before the objects are really deleted. Returns the number of
        // references that were cleared. Not while a call is running.
        size_t ClearDeadReferences();

        // Connect an imported function of the program (its index in
        // Program::externals) to the exported function of the program that the
        // other VM runs. Checks that the function exists, that it is exported and
        // that its parameters and return type are the ones that this program
        // was compiled against. Returns false and the reason when they are not.
        // All the imports must be linked before a call that uses them. Not while
        // a call is running.
        bool LinkExternal(uint32_t index, VM* target, std::string* error);

        // The host's objects that the scripts use by a name (Registry::BindGlobal).
        // The table is indexed by the number that BindGlobal gave. It is not
        // copied: the VMs of a host can share one table, the host changes the
        // values between the calls. The table must outlive the VM (or the next
        // call of this function). Until this has been called all of the host
        // globals are nil. Not while a call is running.
        void SetHostGlobals(const Slot* table, size_t count);
    private:
        struct Frame {
            const Instr* ret_pc;
            Slot* ret_base;
            const Function* ret_fn;
        };
        Slot Run(const Function* entry);
        // Returns false when there is no memory for the copy (the limit of the allocator).
        bool StoreGlobalString(uint32_t index, StringRef text);
        // Clear the storage of the arrays that are script variables and set their headers.
        void ResetGlobalArrays();
        void ReleaseGlobalContainers();
        void CallExternal(uint32_t index, Slot* window, const Function* fn, const Instr* pc, const Frame* top);
        void CallNative(uint32_t index, Slot* args, Slot* ret, const Function* fn, const Instr* pc, const Frame* top);
        void CallIntrinsic(uint32_t id, Slot* args, Slot* ret, const Function* fn, const Instr* pc, const Frame* top);
        std::string Describe(const Function* fn, const Instr* pc) const;
        [[noreturn]]
        void Fail(const char* message, const Function* fn, const Instr* pc, const Frame* top) const;
        // The call stack of the script as text. Also the stack of the script that
        // called this one with an imported function.
        void AppendStack(std::string* trace, const Function* fn, const Instr* pc, const Frame* top) const;
    private:
        const Program* mProgram = nullptr;
        std::unique_ptr<Slot[]> mStack;
        std::vector<Slot> mGlobals;
        // The script variables that are arrays, in the memory form (Program::global_arrays). The block is made of
        // slots to be aligned to 16 bytes.
        std::vector<Slot> mGlobalBytes;
        // The containers of mGlobalBytes that own memory (the buffer of a vector or a dict, the strings of the elements),
        // to give it back. The layout is a copy, the program can have been replaced when it is needed.
        struct GlobalContainer {
            enum class Kind { Array, Vector };
            Kind kind = Kind::Vector;
            uint32_t offset = 0;
            std::vector<uint32_t> strings;
        };
        std::vector<GlobalContainer> mGlobalContainers;
        // The imported functions of the program: the VM that runs the function
        // and the function's index in its program.
        struct ExternalLink {
            VM* target = nullptr;
            uint32_t function = 0;
        };
        std::vector<ExternalLink> mLinks;
        // While the script runs because another script called it: where that
        // script is. For the call stack of an error.
        struct CallerState {
            const VM* vm = nullptr;
            const Function* fn = nullptr;
            const Instr* pc = nullptr;
            const Frame* top = nullptr;
        };
        CallerState mCaller;
        // nil for all the host globals, used until the host gives a table
        std::vector<Slot> mNilHostGlobals;
        const Slot* mHostGlobals = nullptr;
        // The memory of the strings that are made when the script runs. It is
        // freed when the next call from the host begins.
        Arena mArena;
        // The strings that the script variables hold, one for each variable.
        // The string of a variable is replaced when it's assigned but the value
        // may still be in use in the same call so the old string is freed later.
        // The memory comes from the Allocator with the tag Persistent.
        std::vector<MemoryBlock> mGlobalStrings;
        std::vector<MemoryBlock> mGraveyard;
        std::unique_ptr<Frame[]> mFrames;
        size_t mStackSize = 0;
        size_t mMaxFrames = 0;
        bool mRunning = false;
    };

} // namespace
