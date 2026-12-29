// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef __VK_WORKERTHREAD_H__
#define __VK_WORKERTHREAD_H__

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

/*
===============================================================================

	idVkWorkerThread

	One thread that works through jobs in the order they come in, for work that may take longer than a frame
	(simplifying a mesh, splitting it into clusters). idJobSystem is for work that is waited for within the frame.

	A job is made with new and belongs to the thread from Add() until Finished() hands it back. It owns copies of
	all it reads, so the mesh may go away meanwhile. The work function must not use common, idStr or the frame memory.

===============================================================================
*/

template< class type >
class idVkWorkerThread {
public:
	typedef void			( *work_t )( type &job );

							idVkWorkerThread( work_t work );

	void					Add( type *job );			// the first one starts the thread
	type *					Finished( void );			// NULL if none is, delete it after use
	template< class match_t >
	void					Cancel( match_t match );	// the first waiting job for which match( job ) is true
	void					Stop( void );				// throws all jobs away

private:
	std::mutex				lock;
	std::condition_variable	wake;
	std::thread				thread;
	std::deque<type *>		todo;
	std::deque<type *>		done;
	bool					quit;
	work_t					work;

	void					Run( void );
};

/*
====================
idVkWorkerThread::idVkWorkerThread
====================
*/
template< class type >
idVkWorkerThread<type>::idVkWorkerThread( work_t work ) {
	this->work = work;
	quit = false;
}

/*
====================
idVkWorkerThread::Run
====================
*/
template< class type >
void idVkWorkerThread<type>::Run( void ) {
	std::unique_lock<std::mutex> guard( lock );
	while ( true ) {
		while ( !quit && todo.empty() ) {
			wake.wait( guard );
		}
		if ( quit ) {
			return;
		}
		type *job = todo.front();
		todo.pop_front();
		guard.unlock();
		work( *job );
		guard.lock();
		done.push_back( job );
	}
}

/*
====================
idVkWorkerThread::Add
====================
*/
template< class type >
void idVkWorkerThread<type>::Add( type *job ) {
	{
		std::lock_guard<std::mutex> guard( lock );
		todo.push_back( job );
	}
	if ( !thread.joinable() ) {
		thread = std::thread( &idVkWorkerThread<type>::Run, this );
	}
	wake.notify_all();
}

/*
====================
idVkWorkerThread::Finished
====================
*/
template< class type >
type *idVkWorkerThread<type>::Finished( void ) {
	std::lock_guard<std::mutex> guard( lock );
	if ( done.empty() ) {
		return NULL;
	}
	type *job = done.front();
	done.pop_front();
	return job;
}

/*
====================
idVkWorkerThread::Cancel
====================
*/
template< class type >
template< class match_t >
void idVkWorkerThread<type>::Cancel( match_t match ) {
	std::lock_guard<std::mutex> guard( lock );
	for ( size_t i = 0; i < todo.size(); i++ ) {
		if ( match( *todo[i] ) ) {
			delete todo[i];
			todo.erase( todo.begin() + i );
			return;
		}
	}
}

/*
====================
idVkWorkerThread::Stop
====================
*/
template< class type >
void idVkWorkerThread<type>::Stop( void ) {
	{
		std::lock_guard<std::mutex> guard( lock );
		quit = true;
	}
	wake.notify_all();
	if ( thread.joinable() ) {
		thread.join();
	}
	for ( size_t i = 0; i < todo.size(); i++ ) {
		delete todo[i];
	}
	for ( size_t i = 0; i < done.size(); i++ ) {
		delete done[i];
	}
	todo.clear();
	done.clear();
	quit = false;
}

#endif /* !__VK_WORKERTHREAD_H__ */
