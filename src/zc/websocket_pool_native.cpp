#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wtype-limits"
#endif

#ifdef HAS_SSL
#include <websocketpp/config/asio_client.hpp>
#else
#include <websocketpp/config/asio_no_tls_client.hpp>
#endif

#include "zc/websocket_pool.h"

#include <websocketpp/frame.hpp>
#include <websocketpp/client.hpp>
#include <websocketpp/common/thread.hpp>
#include <websocketpp/common/memory.hpp>
#include <fmt/format.h>

#ifdef __clang__
#pragma clang diagnostic pop
#endif

#include <algorithm>
#include <chrono>
#include <map>
#include <mutex>
#include <queue>
#include <string>
#include <thread>

void scripting_log_error_with_context(std::string text);

template <typename... Args>
static void scripting_log_error_with_context(fmt::format_string<Args...> s, Args&&... args)
{
	std::string text = fmt::format(s, std::forward<Args>(args)...);
	scripting_log_error_with_context(text);
}

// Came from https://github.com/zaphoyd/websocketpp/blob/master/tutorials/utility_client/step6.cpp
// and https://github.com/barsnick/websocketpp/commit/3375a500cdee13ea8af271dd099e069c3476e9e0
// w/ minor modifications

#ifdef HAS_SSL
using client_tls = websocketpp::client<websocketpp::config::asio_tls_client>;
using context_ptr = websocketpp::lib::shared_ptr<websocketpp::lib::asio::ssl::context>;
using connection_ptr_tls = client_tls::connection_ptr;
using connection_type_tls = client_tls::connection_type;
using websocketpp::lib::placeholders::_1;
#endif

using client_no_tls = websocketpp::client<websocketpp::config::asio_client>;
using connection_ptr = client_no_tls::connection_ptr;
using connection_type = client_no_tls::connection_type;

using websocketpp::lib::bind;

static int next_connection_id;

using WebSocketMessage = std::pair<WebSocketMessageType, std::string>;

// The handlers (on_*) run on the endpoint's network thread, and everything else on the game's
// thread, so anything both use is guarded by m_mutex.
template <typename T1>
class connection_metadata {
public:
	using ptr = websocketpp::lib::shared_ptr<connection_metadata>;

	connection_metadata(int id, std::string uri)
		: m_id(id)
		, m_uri(uri)
		, m_server("N/A")
	{}

	void set_hdl(websocketpp::connection_hdl hdl) {
		m_hdl = hdl;
	}

	void on_open(T1 * c, websocketpp::connection_hdl hdl) {
		auto con = c->get_con_from_hdl(hdl);
		std::lock_guard lock(m_mutex);
		m_server = con->get_response_header("Server");
		if (m_status == WebSocketStatus::Closing)
		{
			// Closed by the script while still connecting.
			websocketpp::lib::error_code ec;
			c->close(hdl, websocketpp::close::status::normal, "", ec);
		}
		else
			m_status = WebSocketStatus::Open;
	}

	void on_fail(T1 * c, websocketpp::connection_hdl hdl) {
		auto con = c->get_con_from_hdl(hdl);
		std::lock_guard lock(m_mutex);
		m_status = WebSocketStatus::Closed;
		m_server = con->get_response_header("Server");
		m_error_reason = con->get_ec().message();
		// websocketpp collapses every TLS handshake failure into a generic
		// "TLS handshake failed", so append the specific reason if we have one.
		if (!m_tls_error.empty())
			m_error_reason += ": " + m_tls_error;
	}
	
	void on_close(T1 * c, websocketpp::connection_hdl hdl) {
		auto con = c->get_con_from_hdl(hdl);
		std::stringstream s;
		s << "close code: " << con->get_remote_close_code() << " (" 
		<< websocketpp::close::status::get_string(con->get_remote_close_code()) 
		<< "), close reason: " << con->get_remote_close_reason();
		std::lock_guard lock(m_mutex);
		m_status = WebSocketStatus::Closed;
		m_error_reason = s.str();
	}

	void on_message(websocketpp::connection_hdl, T1::message_ptr msg) {
		auto type = WebSocketMessageType::None;
		if (msg->get_opcode() == websocketpp::frame::opcode::text)
			type = WebSocketMessageType::Text;
		else if (msg->get_opcode() == websocketpp::frame::opcode::binary)
			type = WebSocketMessageType::Binary;

		std::lock_guard lock(m_mutex);
		if (!m_released)
			m_messages.emplace(type, msg->get_payload());
	}

	bool has_message() {
		std::lock_guard lock(m_mutex);
		return !m_messages.empty();
	}

	WebSocketMessage pop_message() {
		std::lock_guard lock(m_mutex);
		if (m_messages.empty())
			return {};

		auto message = std::move(m_messages.front());
		m_messages.pop();
		return message;
	}

	websocketpp::connection_hdl get_hdl() const {
		return m_hdl;
	}
	
	int get_id() const {
		return m_id;
	}
	
	WebSocketStatus get_status() {
		std::lock_guard lock(m_mutex);
		return m_status;
	}

	// Nothing will use this connection again.
	void release() {
		std::lock_guard lock(m_mutex);
		m_released = true;
		m_messages = {};
	}

	bool is_done() {
		std::lock_guard lock(m_mutex);
		return m_released && m_status == WebSocketStatus::Closed;
	}

	// Returns the state it was in. A connection that is still being made can't be closed yet:
	// on_open does that.
	WebSocketStatus start_closing() {
		std::lock_guard lock(m_mutex);
		auto status = m_status;
		if (status == WebSocketStatus::Open || status == WebSocketStatus::Connecting)
			m_status = WebSocketStatus::Closing;
		return status;
	}

	std::string get_error() {
		std::lock_guard lock(m_mutex);
		return m_error_reason;
	}

	void set_send_error(std::string error) {
		std::lock_guard lock(m_mutex);
		// Why it closed is more useful than that it can't send.
		if (m_status != WebSocketStatus::Closed)
			m_error_reason = error;
	}

	// Set from the TLS verify callback when certificate verification fails. Only used on the
	// network thread.
	std::string m_tls_error;
private:
	std::mutex m_mutex;
	std::queue<WebSocketMessage> m_messages;
	WebSocketStatus m_status = WebSocketStatus::Connecting;
	bool m_released = false;
	int m_id;
	websocketpp::connection_hdl m_hdl;
	std::string m_uri;
	std::string m_server;
	std::string m_error_reason;
};

#ifdef HAS_SSL
using connection_metadata_tls_ptr = connection_metadata<client_tls>::ptr;

static context_ptr on_tls_init(std::string hostname, connection_metadata_tls_ptr metadata, websocketpp::connection_hdl)
{
	namespace ssl = asio::ssl;

	try {
		auto ctx = websocketpp::lib::make_shared<ssl::context>(ssl::context::tls_client);
		ctx->set_options(ssl::context::default_workarounds |
						ssl::context::no_sslv2 |
						ssl::context::no_sslv3 |
						ssl::context::single_dh_use);

		// Verify the server's certificate chain against the system CA store, and
		// check that the certificate is actually for the host we asked for.
		ctx->set_default_verify_paths();
		ctx->set_verify_mode(ssl::verify_peer);
		ctx->set_verify_callback([hostname, metadata](bool preverified, ssl::verify_context& vctx) {
			bool ok = ssl::host_name_verification(hostname)(preverified, vctx);
			if (!ok && metadata->m_tls_error.empty())
			{
				int err = X509_STORE_CTX_get_error(vctx.native_handle());
				std::string reason = err != X509_V_OK ?
					X509_verify_cert_error_string(err) :
					"certificate does not match host name";
				metadata->m_tls_error = fmt::format("certificate verification failed for {} ({})", hostname, reason);
			}
			return ok;
		});

		return ctx;
	} catch (std::exception& e) {
		// Returning no context makes websocketpp fail the connection, which is the
		// only safe outcome - we must never fall back to an unverified connection.
		metadata->m_tls_error = fmt::format("could not set up TLS ({})", e.what());
		return nullptr;
	}
}
#endif

template <typename T1>
class websocket_endpoint final {
public:
	websocket_endpoint () {
		m_endpoint.clear_access_channels(websocketpp::log::alevel::all);
		m_endpoint.clear_error_channels(websocketpp::log::elevel::all);

		m_endpoint.init_asio();
		m_endpoint.start_perpetual();

		m_thread = websocketpp::lib::make_shared<websocketpp::lib::thread>(&T1::run, &m_endpoint);
	}

	// Every connection must have been released already, which starts closing it.
	~websocket_endpoint() {
		// Give servers a moment to see and answer the close. Don't wait for longer: one may
		// never answer, and a connection that is still being made could yet open and stay open.
		auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
		while (is_closing_any() && std::chrono::steady_clock::now() < deadline)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));

		m_endpoint.stop();
		m_thread->join();
	}

	void secure_handler(connection_metadata<T1>::ptr metadata, std::string host);

	int connect(std::string const & uri, int new_id, std::string& err) {
		websocketpp::lib::error_code ec;

		websocketpp::uri_ptr location = websocketpp::lib::make_shared<websocketpp::uri>(uri);
		if (!location->get_valid())
		{
			err = "Invalid uri";
			return -1;
		}

		// The TLS init handler runs inside get_connection, so it must be registered
		// (with the metadata it reports verification failures to) before then.
		auto metadata_ptr = websocketpp::lib::make_shared<connection_metadata<T1>>(new_id, uri);
		secure_handler(metadata_ptr, location->get_host());

		auto con = m_endpoint.get_connection(location, ec);
		if (ec) {
			err = ec.message();
			return -1;
		}

		std::erase_if(m_connection_list, [](auto& it){ return it.second->is_done(); });

		metadata_ptr->set_hdl(con->get_handle());
		m_connection_list[new_id] = metadata_ptr;

		con->set_open_handler(websocketpp::lib::bind(
			&connection_metadata<T1>::on_open,
			metadata_ptr,
			&m_endpoint,
			websocketpp::lib::placeholders::_1
		));
		con->set_fail_handler(websocketpp::lib::bind(
			&connection_metadata<T1>::on_fail,
			metadata_ptr,
			&m_endpoint,
			websocketpp::lib::placeholders::_1
		));
		con->set_close_handler(websocketpp::lib::bind(
			&connection_metadata<T1>::on_close,
			metadata_ptr,
			&m_endpoint,
			websocketpp::lib::placeholders::_1
		));
		con->set_message_handler(websocketpp::lib::bind(
			&connection_metadata<T1>::on_message,
			metadata_ptr,
			websocketpp::lib::placeholders::_1,
			websocketpp::lib::placeholders::_2
		));

		m_endpoint.connect(con);

		return new_id;
	}

	connection_metadata<T1>::ptr find_connection(int id)
	{
		auto metadata_it = m_connection_list.find(id);
		return metadata_it != m_connection_list.end() ? metadata_it->second : nullptr;
	}

	void close(connection_metadata<T1>::ptr connection) {
		if (connection->start_closing() != WebSocketStatus::Open)
			return;

		websocketpp::lib::error_code ec;
		m_endpoint.close(connection->get_hdl(), websocketpp::close::status::normal, "", ec);
		// The server may have just started closing it too, in which case on_close is still to come.
		if (ec && ec != websocketpp::error::make_error_code(websocketpp::error::invalid_state)) {
			scripting_log_error_with_context("Error initiating close: {}", ec.message());
		}
	}

	void send(connection_metadata<T1>::ptr connection, std::string message, websocketpp::frame::opcode::value op) {
		websocketpp::lib::error_code ec;

		m_endpoint.send(connection->get_hdl(), message, op, ec);
		if (ec) {
			std::string error = "Error sending message: ";
			if (connection->get_status() != WebSocketStatus::Open)
				error += "the websocket is not open";
			else if (ec == websocketpp::processor::error::make_error_code(websocketpp::processor::error::invalid_payload))
				error += "text must be valid UTF-8";
			else
				error += ec.message();
			connection->set_send_error(error);
			scripting_log_error_with_context("{}", error);
		}
	}
private:
	bool is_closing_any() {
		return std::any_of(m_connection_list.begin(), m_connection_list.end(),
			[](auto& it){ return it.second->get_status() == WebSocketStatus::Closing; });
	}

	using con_list = std::map<int, typename connection_metadata<T1>::ptr>;

	T1 m_endpoint;
	websocketpp::lib::shared_ptr<websocketpp::lib::thread> m_thread;

	con_list m_connection_list;
};

#ifdef HAS_SSL
template<>
void websocket_endpoint<client_tls>::secure_handler(connection_metadata_tls_ptr metadata, std::string host)
{
	m_endpoint.set_tls_init_handler(bind(&on_tls_init, host, metadata, ::_1));
}
#endif

template<>
void websocket_endpoint<client_no_tls>::secure_handler(connection_metadata<client_no_tls>::ptr, std::string)
{
}

// end copy/pasted code

#ifdef HAS_SSL
using websocket_endpoint_tls = websocket_endpoint<client_tls>;
static websocket_endpoint_tls* pool_tls;
#endif

using websocket_endpoint_no_tls = websocket_endpoint<client_no_tls>;
static websocket_endpoint_no_tls* pool_no_tls;

int websocket_pool_connect(std::string url, std::string& err)
{
	websocketpp::uri_ptr location = websocketpp::lib::make_shared<websocketpp::uri>(url);
	if (!location->get_valid())
	{
		err = "Invalid url";
		return -1;
	}

	if (location->get_secure())
	{
#ifdef HAS_SSL
		if (!pool_tls)
			pool_tls = new websocket_endpoint_tls();
		return pool_tls->connect(url, next_connection_id++, err);
#else
		err = "Cannot open secure connection (no SSL in this build)";
		return -1;
#endif
	}

	if (!pool_no_tls)
		pool_no_tls = new websocket_endpoint_no_tls();
	return pool_no_tls->connect(url, next_connection_id++, err);
}

void websocket_pool_send(int connection_id, WebSocketMessageType type, const std::string& message)
{
#ifdef HAS_SSL
	if (auto c = pool_tls ? pool_tls->find_connection(connection_id) : nullptr)
		return pool_tls->send(c, message, (websocketpp::frame::opcode::value)type);
#endif
	if (auto c = pool_no_tls ? pool_no_tls->find_connection(connection_id) : nullptr)
		return pool_no_tls->send(c, message, (websocketpp::frame::opcode::value)type);

	scripting_log_error_with_context("No connection found with id {}", connection_id);
}

bool websocket_pool_has_message(int connection_id)
{
#ifdef HAS_SSL
	if (auto c = pool_tls ? pool_tls->find_connection(connection_id) : nullptr)
		return c->has_message();
#endif
	if (auto c = pool_no_tls ? pool_no_tls->find_connection(connection_id) : nullptr)
		return c->has_message();

	scripting_log_error_with_context("No connection found with id {}", connection_id);
	return false;
}

std::pair<WebSocketMessageType, std::string> websocket_pool_receive(int connection_id)
{
#ifdef HAS_SSL
	if (auto c = pool_tls ? pool_tls->find_connection(connection_id) : nullptr)
		return c->pop_message();
#endif
	if (auto c = pool_no_tls ? pool_no_tls->find_connection(connection_id) : nullptr)
		return c->pop_message();

	scripting_log_error_with_context("No connection found with id {}", connection_id);
	return {};
}

WebSocketStatus websocket_pool_status(int connection_id)
{
#ifdef HAS_SSL
	if (auto c = pool_tls ? pool_tls->find_connection(connection_id) : nullptr)
		return c->get_status();
#endif
	if (auto c = pool_no_tls ? pool_no_tls->find_connection(connection_id) : nullptr)
		return c->get_status();

	scripting_log_error_with_context("No connection found with id {}", connection_id);
	return WebSocketStatus::Connecting;
}

std::string websocket_pool_error(int connection_id)
{
#ifdef HAS_SSL
	if (auto c = pool_tls ? pool_tls->find_connection(connection_id) : nullptr)
		return c->get_error();
#endif
	if (auto c = pool_no_tls ? pool_no_tls->find_connection(connection_id) : nullptr)
		return c->get_error();

	scripting_log_error_with_context("No connection found with id {}", connection_id);
	return "";
}

void websocket_pool_close(int connection_id)
{
#ifdef HAS_SSL
	if (auto c = pool_tls ? pool_tls->find_connection(connection_id) : nullptr)
		return pool_tls->close(c);
#endif
	if (auto c = pool_no_tls ? pool_no_tls->find_connection(connection_id) : nullptr)
		return pool_no_tls->close(c);

	scripting_log_error_with_context("No connection found with id {}", connection_id);
}

void websocket_pool_release(int connection_id)
{
#ifdef HAS_SSL
	if (auto c = pool_tls ? pool_tls->find_connection(connection_id) : nullptr)
	{
		c->release();
		return pool_tls->close(c);
	}
#endif
	if (auto c = pool_no_tls ? pool_no_tls->find_connection(connection_id) : nullptr)
	{
		c->release();
		return pool_no_tls->close(c);
	}

	scripting_log_error_with_context("No connection found with id {}", connection_id);
}

// Deletes the endpoint on another thread. That waits for connections to close, and for any host name
// lookup in progress, which can take many seconds and can't be stopped.
template <typename T>
static void destroy_endpoint(T*& endpoint)
{
	if (endpoint)
		std::thread([endpoint]{ delete endpoint; }).detach();
	endpoint = nullptr;
}

void websocket_pool_destroy()
{
#ifdef HAS_SSL
	destroy_endpoint(pool_tls);
#endif
	destroy_endpoint(pool_no_tls);
}
