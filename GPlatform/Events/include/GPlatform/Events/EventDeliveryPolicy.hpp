#pragma once
namespace GPlatform::Events {enum class DeliveryGuarantee{AtMostOnce,AtLeastOnce};struct EventDeliveryPolicy{DeliveryGuarantee guarantee=DeliveryGuarantee::AtMostOnce;bool asynchronous=false;};}
