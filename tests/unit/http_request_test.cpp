#include "http/HttpRequest.hpp"

#include <cassert>

int main()
{
	// 上限を1024バイトにしてリクエスト作成
    HttpRequest request(1024);

	// assert: if condition is correct, nothing occur. if it isn't, forced termination
    assert(request.getState() == HttpRequest::INCOMPLETE);
    assert(request.getErrorCode() == 0);
}
